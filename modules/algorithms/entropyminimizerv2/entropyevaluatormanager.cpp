/*****************************************************************************
 * Copyright 2016 Haye Hinrichsen, Christoph Wick
 *
 * This file is part of Entropy Piano Tuner.
 *
 * Entropy Piano Tuner is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by the
 * Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version.
 *****************************************************************************/

 //=============================================================================
 //                       Message : Entropy evaluator manager (V2 2.4)
 //=============================================================================
 // Copyright 2026 Rodolphe Nesti
 // Based on Entropy Piano Tuner (Copyright 2016 Haye Hinrichsen, Christoph Wick)
 // Created: 2026-11-28


#include "entropyevaluatormanager.h"
#include "core/piano/pianomanager.h"

#include <algorithm>
#include <cstring>
#include <utility>

#include "core/system/log.h"
#include "core/math/mathtools.h"
#include "core/messages/messagehandler.h"
#include "core/messages/messageprojectfile.h"
#include "core/messages/messagechangetuningcurve.h"
#include "core/messages/messagekeydatachanged.h"
#include "core/messages/messageevaluateentropy.h"
#include "core/messages/messageentropyupdate.h"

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

    void EntropyEvaluatorManager::setParameters(const EntropyEvaluator::Parameters& p)
    {
        std::lock_guard<std::mutex> lock(mMutex);
        mParams = p;
        mMoteurSpectra.clear();
        mCommunSpectra.clear();
        mPreparedInputSignatures.clear();
        mPrepared = false;
    }

    void EntropyEvaluatorManager::setPreparedSpectra(
        std::vector<Key::SpectrumType> moteur,
        std::vector<Key::SpectrumType> commun)
    {
        std::lock_guard<std::mutex> lock(mMutex);
        mMoteurSpectra = std::move(moteur);
        mCommunSpectra = std::move(commun);
        mPrepared = !mMoteurSpectra.empty() && !mCommunSpectra.empty();
        if (mPrepared && !mPiano)
            mPiano = &PianoManager::getSingletonPtr()->getPiano();
        mPreparedInputSignatures = mPrepared && mPiano
            ? pianoInputSignatures(*mPiano) : std::vector<std::uint64_t>{};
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
            mMoteurSpectra.clear();
            mCommunSpectra.clear();
            mPreparedInputSignatures.clear();
            mPrepared = false;   // le Piano a changé, il faut repréparer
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
                mPreparedInputSignatures.clear();
                mPrepared = false;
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

    void EntropyEvaluatorManager::evaluate()
    {
        std::lock_guard<std::mutex> lock(mMutex);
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

        // --- Préparation (une fois, ou après changement de Piano/paramètres) ---
        if (!mPrepared)
        {
            EntropyEvaluator evaluator(*mPiano);
            if (!evaluator.prepare(mParams))
            {
                LogW("EntropyEvaluatorManager::evaluate: prepare a échoué");
                return;
            }
            mMoteurSpectra = evaluator.getMoteurSpectra();
            mCommunSpectra = evaluator.getCommunSpectra();
            mPrepared = true;
            mPreparedInputSignatures = pianoInputSignatures(*mPiano);
        }

        // --- Calcul de H_rec et H_courbe ---
        const int N = mPiano->getKeyboard().getNumberOfKeys();
        const double highestFrequency =
            mPiano->getEqualTempFrequency(N - 1, 0, 440) * 1.13;
        const int lowerCutoff = 100;
        const int upperCutoff = std::min(
            Key::NumberOfBins - 100,
            MathTools::roundToInteger(Key::FrequencyToRealIndex(highestFrequency)));

        // Shift = courbe_pitch - recorded_pitch, par touche.
        // On utilise les mêmes formules que EntropyMinimizer, mais sans
        // dépendre de lui (le Piano contient recordedFrequency et
        // computedFrequency).
        const int keyA4 = mPiano->getKeyboard().getKeyNumberOfA4();
        auto recordedPitch = [&](int k) -> int {
            double ET440 = 440.0 * std::pow(2.0, (k - keyA4) / 12.0);
            double f = mPiano->getKey(k).getRecordedFrequency();
            if (f <= 0) return 0;
            return MathTools::roundToInteger(1200.0 * std::log(f / ET440) / MathTools::LOG2);
            };
        auto computedPitch = [&](int k) -> int {
            double ET440 = 440.0 * std::pow(2.0, (k - keyA4) / 12.0);
            double f = mPiano->getKey(k).getComputedFrequency();
            if (f <= 0) return recordedPitch(k);
            return MathTools::roundToInteger(1200.0 * std::log(f / ET440) / MathTools::LOG2);
            };

        auto entropie = [&](const std::vector<Key::SpectrumType>& spectra,
            bool shiftZero, bool moteur) -> double
            {
                Key::SpectrumType acc(Key::NumberOfBins, 0.0);
                for (int k = 0; k < N; ++k)
                {
                    int shift = shiftZero ? 0 : (computedPitch(k) - recordedPitch(k));
                    const Key::SpectrumType& s = spectra[k];
                    for (int m = 0; m < Key::NumberOfBins; ++m)
                    {
                        int src = m - shift;
                        if (src >= 0 && src < Key::NumberOfBins)
                        {
                            // H_moteur applique les coupures de l'optimiseur
                            // à l'indice source. H_commun conserve tous les bins.
                            if (!moteur || (src > lowerCutoff && src < upperCutoff))
                                acc[m] += s[src];
                        }
                    }
                }
                MathTools::normalize(acc);
                return MathTools::computeEntropy(acc);
            };

        const double hRecMoteur = entropie(mMoteurSpectra, true, true);
        const double hCourbeMoteur = entropie(mMoteurSpectra, false, true);
        const double hRecCommun = entropie(mCommunSpectra, true, false);
        const double hCourbeCommun = entropie(mCommunSpectra, false, false);

        LogI("EntropyEvaluatorManager: H_rec_moteur=%.6f H_courbe_moteur=%.6f "
            "H_rec_commun=%.6f H_courbe_commun=%.6f",
            hRecMoteur, hCourbeMoteur, hRecCommun, hCourbeCommun);

        MessageHandler::send<MessageEntropyUpdate>(
            hRecMoteur, hCourbeMoteur, hRecCommun, hCourbeCommun);
    }

} // namespace entropyminimizerv2
