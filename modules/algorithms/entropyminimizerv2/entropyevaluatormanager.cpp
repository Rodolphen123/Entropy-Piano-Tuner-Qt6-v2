/*****************************************************************************
 * Copyright 2026 Rodolphe Nesti
 *
 * Based on Entropy Piano Tuner (Copyright 2016 Haye Hinrichsen, Christoph Wick)
 *
 * This file is part of Entropy Piano Tuner.
 *
 * Entropy Piano Tuner is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by the
 * Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version.
 *
 * Entropy Piano Tuner is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
 * or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License along with
 * Entropy Piano Tuner. If not, see http://gnu.org.
 *****************************************************************************/

//=============================================================================
//     Gestionnaire temps réel des évaluations d'entropie (Lot 2.4)
//     Créé le : 28/11/2026
//=============================================================================


#include "entropyevaluatormanager.h"
#include "curvaturetransitions.h"
#include "core/piano/pianomanager.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>
#include <thread>

#include "core/system/log.h"
#include "core/math/mathtools.h"
#include "core/messages/messagehandler.h"
#include "core/messages/messageprojectfile.h"
#include "core/messages/messagechangetuningcurve.h"
#include "core/messages/messagekeydatachanged.h"
#include "core/messages/messageevaluateentropy.h"
#include "core/messages/messageentropyupdate.h"
#include "auditorypreprocessing.h"

namespace entropyminimizerv2
{
    namespace
    {
        std::uint64_t keyInputSignature(const Key& key)
        {
            std::uint64_t hash = 14695981039346656037ULL;
            auto mix = [&hash](const void* data, std::size_t size) {
                const auto* bytes = static_cast<const unsigned char*>(data);
                for (std::size_t i = 0; i < size; ++i) {
                    hash ^= bytes[i];
                    hash *= 1099511628211ULL;
                }
            };

            const auto& spectrum = key.getSpectrum();
            const std::size_t spectrumSize = spectrum.size();
            mix(&spectrumSize, sizeof(spectrumSize));
            if (!spectrum.empty())
                mix(spectrum.data(), spectrum.size() * sizeof(double));

            const double recordedFrequency = key.getRecordedFrequency();
            const double measuredInharmonicity = key.getMeasuredInharmonicity();
            const bool recorded = key.isRecorded();
            mix(&recordedFrequency, sizeof(recordedFrequency));
            mix(&measuredInharmonicity, sizeof(measuredInharmonicity));
            mix(&recorded, sizeof(recorded));
            return hash;
        }

        std::vector<std::uint64_t> pianoInputSignatures(const Piano& piano)
        {
            const int keyCount = piano.getKeyboard().getNumberOfKeys();
            std::vector<std::uint64_t> signatures;
            signatures.reserve(keyCount);
            for (int k = 0; k < keyCount; ++k)
                signatures.push_back(keyInputSignature(piano.getKey(k)));
            return signatures;
        }

        double computeBreakPenalty(const Piano& piano,
            const EntropyEvaluator::Parameters& params)
        {
            const int keyCount = piano.getKeyboard().getNumberOfKeys();
            if (keyCount < 3) return 0.0;

            int breakKey = params.breakKeyIndex > 0
                ? params.breakKeyIndex : piano.getKeyboard().getNumberOfBassKeys();
            breakKey = std::max(1, std::min(keyCount - 1, breakKey));
            const CurvatureTransitions transitions{breakKey, params.extraCurvatureBreak1,
                params.extraCurvatureBreak2, params.breakAttenuation};
            const int keyA4 = piano.getKeyboard().getKeyNumberOfA4();
            std::vector<double> pitches(static_cast<size_t>(keyCount), 0.0);
            for (int k = 0; k < keyCount; ++k)
            {
                const double et440 = 440.0 * std::pow(2.0, (k - keyA4) / 12.0);
                double frequency = piano.getKey(k).getComputedFrequency();
                if (frequency <= 0.0) frequency = piano.getKey(k).getRecordedFrequency();
                if (frequency > 0.0)
                    pitches[static_cast<size_t>(k)] = 1200.0 * std::log(frequency / et440) / MathTools::LOG2;
            }

            double result = 0.0;
            for (int center = 1; center + 1 < keyCount; ++center)
            {
                const double weight = transitions.weight(center);
                const double secondDifference = pitches[static_cast<size_t>(center + 1)]
                    - 2.0 * pitches[static_cast<size_t>(center)]
                    + pitches[static_cast<size_t>(center - 1)];
                result += weight * secondDifference * secondDifference;
            }
            return result;
        }
    }

    //-----------------------------------------------------------------------------
    //                          Singleton + auto-init
    //-----------------------------------------------------------------------------

    EntropyEvaluatorManager& EntropyEvaluatorManager::getInstance()
    {
        static EntropyEvaluatorManager instance;
        return instance;
    }

    // L'initialisation du listener est faite par initializePlugin(), appelée
    // par CalculationManager après le retour de LoadLibrary.

    //-----------------------------------------------------------------------------
    //                              Constructor
    //-----------------------------------------------------------------------------

    EntropyEvaluatorManager::EntropyEvaluatorManager() :
        MessageListener()
    {
        LogI("EntropyEvaluatorManager: created");
    }

    EntropyEvaluatorManager::~EntropyEvaluatorManager()
    {
        if (mPreparationThread.joinable())
            mPreparationThread.join();
    }

    void EntropyEvaluatorManager::setParameters(const EntropyEvaluator::Parameters& p)
    {
        std::lock_guard<std::mutex> lock(mMutex);
        mParams = p;
        mObjectiveInitialPitch.clear();
        mMoteurSpectra.clear();
        mCommunSpectra.clear();
        mMoteurSpectraCalculate.clear();
        mCommunSpectraCalculate.clear();
        mPreparedInputSignatures.clear();
        mAccumulatorsReady = false;
        mPrepared = false;
        ++mPreparationGeneration;
    }

    void EntropyEvaluatorManager::setObjectiveReference(double lambda, double anchorWeight,
        int anchorEnd, const std::vector<double>& initialPitch)
    {
        std::lock_guard<std::mutex> lock(mMutex);
        mSelectionLambda = lambda;
        mAnchorWeight = anchorWeight;
        mAnchorEnd = anchorEnd;
        mObjectiveInitialPitch = initialPitch;
    }

    void EntropyEvaluatorManager::setPreparedSpectra(
        std::vector<Key::SpectrumType> moteur,
        std::vector<Key::SpectrumType> commun,
        std::vector<Key::SpectrumType> moteurCalculate,
        std::vector<Key::SpectrumType> communCalculate)
    {
        std::lock_guard<std::mutex> lock(mMutex);
        mMoteurSpectra = std::move(moteur);
        mCommunSpectra = std::move(commun);
        mMoteurSpectraCalculate = std::move(moteurCalculate);
        mCommunSpectraCalculate = std::move(communCalculate);
        mPrepared = !mMoteurSpectra.empty() && !mCommunSpectra.empty()
            && mMoteurSpectraCalculate.size() == mMoteurSpectra.size()
            && mCommunSpectraCalculate.size() == mCommunSpectra.size();
        if (mPrepared && !mPiano)
            mPiano = &PianoManager::getSingletonPtr()->getPiano();
        mPreparedInputSignatures = mPrepared && mPiano
            ? pianoInputSignatures(*mPiano) : std::vector<std::uint64_t>{};
        if (mPrepared)
            initializeAccumulators();
        mAccumulatorsReady = mPrepared;
    }

    //-----------------------------------------------------------------------------
    //                          handleMessage
    //-----------------------------------------------------------------------------

    void EntropyEvaluatorManager::handleMessage(MessagePtr m)
    {
        switch (m->getType())
        {
        case Message::MSG_PROJECT_FILE:
        {
            auto mpf = std::static_pointer_cast<MessageProjectFile>(m);
            std::lock_guard<std::mutex> lock(mMutex);
            mPiano = &mpf->getPiano();
            mObjectiveInitialPitch.clear();
            mMoteurSpectra.clear();
            mCommunSpectra.clear();
            mMoteurSpectraCalculate.clear();
            mCommunSpectraCalculate.clear();
            mPreparedInputSignatures.clear();
            mPrepared = false;   // le Piano a changé, il faut repréparer
            mAccumulatorsReady = false;
            ++mPreparationGeneration;
            mLastCurveShifts.clear();
            mAccumulatorMoteur.clear();
            mAccumulatorCommun.clear();
            LogI("EntropyEvaluatorManager: Piano mis à jour");
            break;
        }
        case Message::MSG_KEY_DATA_CHANGED:
        {
            auto changed = std::static_pointer_cast<MessageKeyDataChanged>(m);
            std::lock_guard<std::mutex> lock(mMutex);
            const int index = changed->getIndex();
            const Key* key = changed->getKey();
            if (mPrepared && (!key || index < 0
                || index >= static_cast<int>(mPreparedInputSignatures.size())
                || keyInputSignature(*key) != mPreparedInputSignatures[index]))
            {
                // Ce message signale aussi les changements de fréquence calculée.
                // La signature ne couvre que les entrées acoustiques, donc ces
                // changements de courbe conservent les spectres préparés.
                mMoteurSpectra.clear();
                mCommunSpectra.clear();
                mMoteurSpectraCalculate.clear();
                mCommunSpectraCalculate.clear();
                mPreparedInputSignatures.clear();
                mPrepared = false;
                mAccumulatorsReady = false;
                ++mPreparationGeneration;
                mLastCurveShifts.clear();
                mAccumulatorMoteur.clear();
                mAccumulatorCommun.clear();
                LogI("EntropyEvaluatorManager: cache invalide après changement des données acoustiques de la touche %d",
                    index);
            }
            break;
        }
        case Message::MSG_EVALUATE_ENTROPY:
            evaluate();
            break;
        case Message::MSG_CHANGE_TUNING_CURVE:
        {
            auto change = std::static_pointer_cast<MessageChangeTuningCurve>(m);
            // Le moteur émet ce message à chaque mise à jour acceptée. Seules
            // les retouches utilisateur déclenchent l'évaluation complète.
            if (change->getOrigin() == MessageChangeTuningCurve::Origin::Manual)
                evaluate();
            break;
        }
        default:
            break;
        }
    }

    //-----------------------------------------------------------------------------
    //                              evaluate
    //-----------------------------------------------------------------------------

    void EntropyEvaluatorManager::addShiftedSpectrum(
        Key::SpectrumType& accumulator, const Key::SpectrumType& spectrum,
        double shift, double factor, bool moteur) const
    {
        const int lowerCutoff = 100;
        const int upperCutoff = EntropyEvaluator::motorUpperCutoff(
            mPiano->getEqualTempFrequency(
                mPiano->getKeyboard().getNumberOfKeys() - 1, 0, 440) * 1.13,
            mParams.upperCutoffHz);
        int q = static_cast<int>(std::floor(shift));
        double phi = shift - q;
        if (phi >= 1.0 - 1e-12) { ++q; phi = 0.0; }
        if (phi < 1e-12) phi = 0.0;
        const auto shifted = AuditoryPreprocessing::computeShiftedMollifiedSpectrum(
            spectrum, q, phi,
            moteur ? mParams.mollifierScale : 1.0,
            moteur ? mParams.maxBassWidth : 1e9);
        for (int m = 0; m < Key::NumberOfBins; ++m)
            if (!moteur || (m > lowerCutoff && m < upperCutoff))
                accumulator[m] += factor * shifted[m];
    }

    void EntropyEvaluatorManager::initializeAccumulators()
    {
        const int N = mPiano->getKeyboard().getNumberOfKeys();
        mAccumulatorMoteur.assign(Key::NumberOfBins, 0.0);
        mAccumulatorCommun.assign(Key::NumberOfBins, 0.0);
        Key::SpectrumType recMoteur(Key::NumberOfBins, 0.0);
        Key::SpectrumType recCommun(Key::NumberOfBins, 0.0);
        mLastCurveShifts.assign(N, 0);
        for (int k = 0; k < N; ++k) {
            addShiftedSpectrum(recMoteur, mMoteurSpectraCalculate[k], 0.0, 1.0, true);
            addShiftedSpectrum(recCommun, mCommunSpectraCalculate[k], 0.0, 1.0, false);
            const double et440 = 440.0 * std::pow(2.0,
                (k - mPiano->getKeyboard().getKeyNumberOfA4()) / 12.0);
            const double recorded = mPiano->getKey(k).getRecordedFrequency();
            const double computed = mPiano->getKey(k).getComputedFrequency();
            const double r = recorded > 0.0
                ? 1200.0 * std::log(recorded / et440) / MathTools::LOG2 : 0.0;
            const double c = computed > 0.0
                ? 1200.0 * std::log(computed / et440) / MathTools::LOG2 : r;
            mLastCurveShifts[k] = c - r;
            addShiftedSpectrum(mAccumulatorMoteur, mMoteurSpectraCalculate[k], c-r, 1.0, true);
            addShiftedSpectrum(mAccumulatorCommun, mCommunSpectraCalculate[k], c-r, 1.0, false);
        }
        MathTools::normalize(recMoteur);
        MathTools::normalize(recCommun);
        mHRecMoteur = MathTools::computeEntropy(recMoteur);
        mHRecCommun = MathTools::computeEntropy(recCommun);
    }

    void EntropyEvaluatorManager::evaluate()
    {
        bool joinPrevious = false;
        {
            std::lock_guard<std::mutex> guard(mMutex);
            joinPrevious = !mPreparing && mPreparationThread.joinable();
        }
        if (joinPrevious)
            mPreparationThread.join();

        std::unique_lock<std::mutex> lock(mMutex);
        if (!mPiano)
        {
            mPiano = &PianoManager::getSingletonPtr()->getPiano();
            mPrepared = false;
        }

        if (!mPiano)
        {
            LogW("EntropyEvaluatorManager::evaluate: pas de Piano");
            return;
        }

        // Évaluer peut être appelé avant tout calcul, ou après une modification
        // de la fiche piano. Ces paramètres ne nécessitent pas de refaire les
        // spectres préparés : ils interviennent uniquement dans R_Break.
        ConstSingleAlgorithmParametersPtr curvatureParams;
        for (const auto& params : mPiano->getAlgorithmParameters().getParameters())
        {
            if (params && params->getAlgorithmName() == "entropyminimizerv2")
            {
                curvatureParams = params;
                break;
            }
        }
        const int mainBreak = curvatureParams && curvatureParams->hasIntParameter("breakKeyIndex")
            ? curvatureParams->getIntParameter("breakKeyIndex") : 0;
        const std::string mode = curvatureParams && curvatureParams->hasStringParameter("extraCurvatureTransitions")
            ? curvatureParams->getStringParameter("extraCurvatureTransitions") : "both";
        const double alpha = curvatureParams && curvatureParams->hasDoubleParameter("breakAttenuation")
            ? curvatureParams->getDoubleParameter("breakAttenuation") : 0.1;
        const auto& keyboard = mPiano->getKeyboard();
        const int keyCount = keyboard.getNumberOfKeys();
        const auto validBoundary = [keyCount](int key) { return key > 0 && key < keyCount ? key : 0; };
        const auto transitions = makeCurvatureTransitions(0, curvatureTransitionMode(mode),
            validBoundary(keyboard.getFirstCurvatureBreak()),
            validBoundary(keyboard.getTrebleCurvatureBreak()), alpha);
        mParams.breakKeyIndex = mainBreak;
        mParams.extraCurvatureBreak1 = transitions.first;
        mParams.extraCurvatureBreak2 = transitions.second;
        mParams.breakAttenuation = transitions.alpha;

        // Après réouverture d'un .ept, aucun minimiseur n'a nécessairement
        // préparé l'évaluateur. Relire aussi les paramètres spectraux du piano.
        // Une modification de ces paramètres impose une nouvelle préparation.
        auto spectral = mParams;
        spectral.highFrequencyPeaksPolicy = 2;
        if (curvatureParams && curvatureParams->hasStringParameter("highFrequencyPeaksPolicy"))
        {
            const auto& policy = curvatureParams->getStringParameter("highFrequencyPeaksPolicy");
            if (policy == "legacy") spectral.highFrequencyPeaksPolicy = 0;
            else if (policy == "off") spectral.highFrequencyPeaksPolicy = 1;
            else if (policy == "t4") spectral.highFrequencyPeaksPolicy = 3;
            else if (policy == "filtered") spectral.highFrequencyPeaksPolicy = 4;
            else if (policy == "filtered_t4") spectral.highFrequencyPeaksPolicy = 5;
            else if (policy == "progressive") spectral.highFrequencyPeaksPolicy = 6;
            else if (policy == "progressive_t4") spectral.highFrequencyPeaksPolicy = 7;
        }
        else if (curvatureParams && curvatureParams->hasIntParameter("highFrequencyPeaksPolicy"))
            spectral.highFrequencyPeaksPolicy = curvatureParams->getIntParameter("highFrequencyPeaksPolicy");
        spectral.inharmonicityPolicy = 1;
        if (curvatureParams && curvatureParams->hasStringParameter("inharmonicityPolicy"))
            spectral.inharmonicityPolicy = curvatureParams->getStringParameter("inharmonicityPolicy") == "replace" ? 0 : 1;
        else if (curvatureParams && curvatureParams->hasIntParameter("inharmonicityPolicy"))
            spectral.inharmonicityPolicy = curvatureParams->getIntParameter("inharmonicityPolicy");
        const auto number = [&](const char* id, double fallback)
        { return curvatureParams && curvatureParams->hasDoubleParameter(id) ? curvatureParams->getDoubleParameter(id) : fallback; };
        const auto string = [&](const char* id, const char* fallback) -> std::string
        { return curvatureParams && curvatureParams->hasStringParameter(id) ? curvatureParams->getStringParameter(id) : fallback; };
        spectral.t4Weight = number("t4Weight", 0.20);
        spectral.bassLowPartialsEnabled = string("bassLowPartialsPolicy", "off") == "inject_n13";
        spectral.bassLowPartialsWeight = number("bassLowPartialsWeight", 0.20);
        spectral.bassLowPartialsExponent = number("bassLowPartialsExponent", 1.4);
        spectral.bassLowPartialsRawRatioThreshold = number("bassLowPartialsRawRatioThreshold", 0.20);
        spectral.bassPartialWeightProfile = string("bassPartialWeightProfile", "0.10,0.14,0.20,0.31,0.50,0.80,1.00,0.80,0.50,0.31,0.20,0.14,0.10,0.08,0.06,0.05,0.04,0.03,0.03,0.02");
        spectral.bassPartialScope = string("bassPartialScope", "break");
        spectral.mollifierScale = number("scale", 1.0);
        spectral.maxBassWidth = number("maxBassWidth", 50.0);
        spectral.upperCutoffHz = number("upperCutoffHz", 8000.0);
        const bool changed = spectral.highFrequencyPeaksPolicy != mParams.highFrequencyPeaksPolicy
            || spectral.inharmonicityPolicy != mParams.inharmonicityPolicy
            || spectral.t4Weight != mParams.t4Weight
            || spectral.bassLowPartialsEnabled != mParams.bassLowPartialsEnabled
            || spectral.bassLowPartialsWeight != mParams.bassLowPartialsWeight
            || spectral.bassLowPartialsExponent != mParams.bassLowPartialsExponent
            || spectral.bassLowPartialsRawRatioThreshold != mParams.bassLowPartialsRawRatioThreshold
            || spectral.bassPartialWeightProfile != mParams.bassPartialWeightProfile
            || spectral.bassPartialScope != mParams.bassPartialScope
            || spectral.mollifierScale != mParams.mollifierScale
            || spectral.maxBassWidth != mParams.maxBassWidth
            || spectral.upperCutoffHz != mParams.upperCutoffHz;
        if (changed)
        {
            mParams = spectral;
            mPrepared = false;
            mAccumulatorsReady = false;
            ++mPreparationGeneration;
        }

        // --- Préparation (une fois, ou après changement de Piano/paramètres) ---
        if (!mPrepared)
        {
            if (mPreparing)
                return;
            mPreparing = true;
            const std::uint64_t generation = mPreparationGeneration;
            Piano pianoSnapshot(*mPiano);
            const auto params = mParams;
            MessageHandler::send<MessageEntropyUpdate>(0.0, 0.0, 0.0, 0.0, false, true);
            mPreparationThread = std::thread([this, generation, pianoSnapshot = std::move(pianoSnapshot), params]() mutable {
                EntropyEvaluator evaluator(pianoSnapshot);
                const bool ready = evaluator.prepare(params);
                bool installed = false;
                {
                    std::lock_guard<std::mutex> guard(mMutex);
                    mPreparing = false;
                    if (ready && generation == mPreparationGeneration && mPiano) {
                        mMoteurSpectra = evaluator.getMoteurSpectra();
                        mCommunSpectra = evaluator.getCommunSpectra();
                        mMoteurSpectraCalculate = evaluator.getMoteurSpectraCalculate();
                        mCommunSpectraCalculate = evaluator.getCommunSpectraCalculate();
                        mPrepared = true;
                        mPreparedInputSignatures = pianoInputSignatures(pianoSnapshot);
                        mAccumulatorsReady = false;
                        installed = true;
                    }
                }
                if (installed) {
                    MessageHandler::send<MessageEvaluateEntropy>();
                } else {
                    MessageHandler::send<MessageEntropyUpdate>(0.0, 0.0, 0.0, 0.0, false, false, true);
                }
            });
            lock.unlock();
            return;
        }

        if (!mPiano)
        {
            LogW("EntropyEvaluatorManager::evaluate: pas de Piano");
            return;
        }

        if (!mAccumulatorsReady) {
            initializeAccumulators();
            mAccumulatorsReady = true;
        }

        // --- Calcul de H_rec et H_courbe ---
        const int N = mPiano->getKeyboard().getNumberOfKeys();
        const int keyA4 = mPiano->getKeyboard().getKeyNumberOfA4();
        auto recordedPitch = [&](int k) -> double {
            double ET440 = 440.0 * std::pow(2.0, (k - keyA4) / 12.0);
            double f = mPiano->getKey(k).getRecordedFrequency();
            if (f <= 0) return 0;
            return 1200.0 * std::log(f / ET440) / MathTools::LOG2;
            };
        auto computedPitch = [&](int k) -> double {
            double ET440 = 440.0 * std::pow(2.0, (k - keyA4) / 12.0);
            double f = mPiano->getKey(k).getComputedFrequency();
            if (f <= 0) return recordedPitch(k);
            return 1200.0 * std::log(f / ET440) / MathTools::LOG2;
            };

        for (int k = 0; k < N; ++k) {
            const double shift = computedPitch(k) - recordedPitch(k);
            if (shift == mLastCurveShifts[k]) continue;
            addShiftedSpectrum(mAccumulatorMoteur, mMoteurSpectraCalculate[k], mLastCurveShifts[k], -1.0, true);
            addShiftedSpectrum(mAccumulatorMoteur, mMoteurSpectraCalculate[k], shift, 1.0, true);
            addShiftedSpectrum(mAccumulatorCommun, mCommunSpectraCalculate[k], mLastCurveShifts[k], -1.0, false);
            addShiftedSpectrum(mAccumulatorCommun, mCommunSpectraCalculate[k], shift, 1.0, false);
            mLastCurveShifts[k] = shift;
        }
        Key::SpectrumType curveMoteur(mAccumulatorMoteur);
        Key::SpectrumType curveCommun(mAccumulatorCommun);
        MathTools::normalize(curveMoteur);
        MathTools::normalize(curveCommun);
        const double hRecMoteur = mHRecMoteur;
        const double hRecCommun = mHRecCommun;
        const double hCourbeMoteur = MathTools::computeEntropy(curveMoteur);
        const double hCourbeCommun = MathTools::computeEntropy(curveCommun);
        const double rBreak = computeBreakPenalty(*mPiano, mParams);
        const bool objectiveAvailable = mObjectiveInitialPitch.size() == static_cast<size_t>(keyCount);
        double objective = 0.0;
        if (objectiveAvailable)
        {
            double anchor = 0.0;
            const int a4 = mPiano->getKeyboard().getKeyNumberOfA4();
            const int end = std::clamp(mAnchorEnd, 0, keyCount);
            for (int k = 0; k < end; ++k)
            {
                double f = mPiano->getKey(k).getComputedFrequency();
                if (f <= 0.0) f = mPiano->getKey(k).getRecordedFrequency();
                if (f <= 0.0) continue;
                const double et = 440.0 * std::pow(2.0, (k - a4) / 12.0);
                const double pitch = 1200.0 * std::log(f / et) / MathTools::LOG2;
                const double delta = pitch - mObjectiveInitialPitch[static_cast<size_t>(k)];
                anchor += delta * delta;
            }
            objective = hCourbeMoteur + mSelectionLambda * rBreak + mAnchorWeight * anchor;
        }
        const double selectionLambda = mSelectionLambda;

        LogI("EntropyEvaluatorManager: H_rec_moteur=%.6f H_courbe_moteur=%.6f "
            "H_rec_commun=%.6f H_courbe_commun=%.6f R_Break=%.6f",
            hRecMoteur, hCourbeMoteur, hRecCommun, hCourbeCommun, rBreak);

        lock.unlock();
        MessageHandler::send<MessageEntropyUpdate>(
            hRecMoteur, hCourbeMoteur, hRecCommun, hCourbeCommun,
            true, false, false, rBreak, true, objective, selectionLambda, objectiveAvailable);
    }

} // namespace entropyminimizerv2
