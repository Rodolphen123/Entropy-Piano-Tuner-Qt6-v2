/*****************************************************************************
 * Copyright 2016 Haye Hinrichsen, Christoph Wick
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
 * Entropy Piano Tuner. If not, see http://www.gnu.org/licenses/.
 *****************************************************************************/

//=============================================================================
//                       Iterative entropy minimization
//=============================================================================

// mode debug
//#define CONFIG_ENABLE_XMGRACE

#include "entropyminimizerv2.h"
#include "entropyevaluator.h"
#include "core/messages/messageentropyupdate.h"
#include "core/messages/messagetuningcandidates.h"
#include "entropyevaluatormanager.h"

#include <random>
#include <iostream>
#include <algorithm>
#include <sstream>
#include <functional>
#include <limits>
#include <set>
#include <utility>
#include <chrono>
#include <cctype>
#include <cmath>
#include <array>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QUuid>

#include "core/system/eptexception.h"
#include "core/piano/piano.h"
#include "core/math/mathtools.h"
#include "core/system/timer.h"
#include "core/system/log.h"
#include "core/messages/messagehandler.h"
#include "core/messages/messagechangetuningcurve.h"
#include "core/messages/messagecaluclationprogress.h"

#include "auditorypreprocessing.h"


ALGORITHM_CPP_START(entropyminimizerv2)

#if !defined(EPT_STATIC_ALGORITHMS)
// Appelé par CalculationManager après le chargement de la DLL, hors des
// constructeurs statiques exécutés sous le verrou du chargeur Windows.
extern "C" ALGORITHM_PLUGIN_EXPORT void initializePlugin()
{
    EntropyEvaluatorManager::getInstance();
}
#endif

namespace
{
struct TraditionalCandidateConfig
{
    double gridCents = 0.1;
    double tieToleranceBpsSquared = 1e-12;
    double c1OctaveTarget = 0.35;
    double c1F3Target = 7.0;
    double c1CSharp4Target = 9.0;
    double c1F4Target = 11.0;
    double c1FifthTarget = -0.70;
    double c1FourthTarget = 0.70;
    double c1ProgressionMargin = 0.25;
    double c1ProgressionPenalty = 50.0;
    double c2FifthTarget = -0.70;
    double c2FourthTarget = 0.70;
    int c2PivotOffset = -2;
    double c3FifthTarget = -0.65;
    double c3FourthTarget = 0.65;
    double trebleOctaveMidTarget = 0.30;
    double trebleOctaveHighTarget = 0.45;
    int trebleOctaveMidMaximumOffset = 16;
    double trebleOctaveMinimum = 0.05;
    double trebleOctave42Target = 0.25;
    int trebleOctave42MaximumOffset = 20;
    double bassOctave21Target = 0.20;
    double bassOctave42Target = 0.25;
    double bassOctave63Target = 0.25;
    double bassOctave21Minimum = 0.02;
    int bassOctave63WeightOffset = -30;
    double bassOctave63WeightBelowA4Minus30 = 2.0;
    int extensionIntervalMinimumOffset = -32;
    int extensionIntervalMaximumOffset = 14;
    double fifthRangeMinimum = -0.65;
    double fifthRangeMaximum = -0.50;
    double fourthRangeMinimum = 0.50;
    double fourthRangeMaximum = 0.65;
    double extensionIntervalRangePenaltyWeight = 1.0;
    double sixthProgressionPenaltyWeight = 1.0;
    double sixthProgressionMinimum = 0.15;
    int sixthProgressionMaximumOffset = 10;
    int octaveBatchMaxKeys = 12;
};
}

//-----------------------------------------------------------------------------
//                             Constructor
//-----------------------------------------------------------------------------

///////////////////////////////////////////////////////////////////////////////
/// \brief Constructor
/// \param piano : The complete piano structure will be copied from here
///////////////////////////////////////////////////////////////////////////////

EntropyMinimizer::EntropyMinimizer(const Piano &piano,
                                   const AlgorithmFactoryDescription &description) :
    Algorithm(piano, description),
    mInitialPitch(mNumberOfKeys),
    mRecalculateEntropy(false),
    mRecalculateKey(-1),
    mAccumulatorCommun(NumberOfBins),
    mRecalculateFrequency(0)

{
    mSearch.pitch.resize(static_cast<size_t>(mNumberOfKeys));
    // The UI can edit its parameters while the worker is running.
    // Keep an independent copy for this run and its log.
    mDisplayParameters = mParameters;
    if (mParameters)
    {
        mParameters = std::make_shared<SingleAlgorithmParameters>(*mParameters);
        // The piano sheet is authoritative for the wound/plain boundary.
        // Ignore overrides saved by older versions of the algorithm dialog.
        mParameters->setIntParameter("breakKeyIndex", 0);
    }

    // Define cutoffs for the logarithmic spectra
    // In order to be able to shift them up and down by up to one half tone,
    // there should be a section of 100 cent at each end which is zero.
    double highestfrequency = mPiano.getEqualTempFrequency(mNumberOfKeys-1,0,440)*1.13;
    mLowerCutoff = 100;
    mUpperCutoff = std::min(NumberOfBins-100,
                   MathTools::roundToInteger(ftom(highestfrequency)));
}


//-----------------------------------------------------------------------------
//			   Worker function running in an independent thread
//-----------------------------------------------------------------------------

///////////////////////////////////////////////////////////////////////////////
/// \brief Main calculation, running in an independent thread.
///
/// This is the main function which carries out the calculation. First it
/// calls the function for auditory preprocessing, then it manages the
/// Monte Carlo iteration.
///////////////////////////////////////////////////////////////////////////////

void EntropyMinimizer::algorithmWorkerFunction()
{
    const auto workerStart = std::chrono::steady_clock::now();
    const bool diagnosticOnly = mParameters && mParameters->hasStringParameter("searchMode")
        && (mParameters->getStringParameter("searchMode") == "cutoffdiagnostic"
            || mParameters->getStringParameter("searchMode") == "bassdiagnostic");
    std::vector<double> existingPitch;
    if (diagnosticOnly)
    {
        for (int k = 0; k < mNumberOfKeys; ++k)
        {
            const double frequency = mKeyboard[k].getComputedFrequency();
            if (!(frequency > 0.0) || !std::isfinite(frequency))
            {
                LogW("Cutoff diagnostic: no valid existing pitch for key %d", k);
                return;
            }
            existingPitch.push_back(getPitchET440(k, frequency));
        }
    }
    const double configuredCutoff = mParameters && mParameters->hasDoubleParameter("upperCutoffHz")
        ? mParameters->getDoubleParameter("upperCutoffHz") : 8000.0;
    mUpperCutoff = EntropyEvaluator::motorUpperCutoff(
        mPiano.getEqualTempFrequency(mNumberOfKeys - 1, 0, 440) * 1.13, configuredCutoff);
    LogI("EntropyMinimizerV2: upper cutoff = %.1f Hz (%s)",
        Key::IndexToFrequency(mUpperCutoff), configuredCutoff > 0.0 ? "configured" : "auto");
    // show initially a horizontal tuning curve
    for (int k=0; !diagnosticOnly && k<mNumberOfKeys; k++)
    {
        double f = mPiano.getEqualTempFrequency(k,0,440);
        mKeyboard[k].setComputedFrequency(f);
        updateTuningCurve(k, f);
    }

    bool success = performAuditoryPreprocessing();

    if (success)
    {
        LogI("Compute initial condition");
        ComputeInitialTuningCurve(!diagnosticOnly);

        if (diagnosticOnly)
        {
            mSearch.pitch = std::move(existingPitch);
            std::vector<const Key::SpectrumType*> sources;
            for (int k = 0; k < mNumberOfKeys; ++k)
                sources.push_back(&mKeys[k].getSpectrumCalculate());
            const double scale = mParameters->getDoubleParameter("scale");
            const double width = mParameters->getDoubleParameter("maxBassWidth");
            if (!mSearch.bank.build(sources, mRecordedPitches, scale, width))
            {
                LogW("Cutoff diagnostic: could not build spectral bank");
                return;
            }
            writeRunLog({}, "existing-curve", std::chrono::duration<double>(
                std::chrono::steady_clock::now() - workerStart).count(), "completed",
                !mCommunSpectra.empty());
            return;
        }

        msleep(500);

        MessageHandler::send<MessageCaluclationProgress>
                (MessageCaluclationProgress::CALCULATION_ENTROPY_REDUCTION_STARTED);

        LogI("Start entropy minimization");
        minimizeEntropyDeterministic();
        mFrozenSearchInputs.reset();

        LogI("CalculationManager: Stop calculation");
    }
}



//-----------------------------------------------------------------------------
//			            Message listener and dispatcher
//-----------------------------------------------------------------------------

///////////////////////////////////////////////////////////////////////////////
/// \brief Message listener and dispatcher for mouse clicks in the tuning curve
///
/// The tuninng curve can be manipulated manually, i.e., individual markers
/// can be moved with the mouse. If the calculation is running this requires
/// to reset the entropy calculation (which is usually higher after the
/// manipulation). This function sets the corresponding flags.
/// \param m : Pointer to the message.
///////////////////////////////////////////////////////////////////////////////

void EntropyMinimizer::handleMessage(MessagePtr m)
{
    EptAssert(m, "Message has to exist!");

    switch (m->getType())
    {
        case Message::MSG_CHANGE_TUNING_CURVE:
        {
            auto message(std::static_pointer_cast<MessageChangeTuningCurve>(m));
            if (message->getOrigin() != MessageChangeTuningCurve::Origin::Manual)
                break;
            double f = message->getFrequency();
            int keynumber = message->getKeyNumber();
            if (keynumber>=0) if (f != mKeyboard[keynumber].getComputedFrequency())
            {
                LogI ("Manual change of tuning curve during computation");
                std::lock_guard<std::mutex> lock(mManualChangeMutex);
                mRecalculateEntropy = true;
                mRecalculateFrequency = f;
                mRecalculateKey = keynumber;
#if CONFIG_ENABLE_XMGRACE
                writeSpectrum(keynumber,"modified",mSearch.pitch[keynumber]-getRecordedPitchET440(keynumber));
#endif // CONFIG_ENABLE_XMGRACE

            }
        }
        break;
        // V2 (2.4): une retouche manuelle va changer H_courbe.
        // Le recalcul effectif se fait dans minimizeEntropy(), mais on
        // peut envoyer un message immédiat pour rafraîchir l'UI.
        // (Le calcul de H_courbe_commun se fera au prochain acceptUpdate.)
    default:
        break;
    }
}


//-----------------------------------------------------------------------------
//                         Auditory preprocessing
//-----------------------------------------------------------------------------

///////////////////////////////////////////////////////////////////////////////
/// \brief Auditory preprocessing
///
/// A large part of the computation is a sensible preprocessing of the
/// logarithmically binned spectra.
///////////////////////////////////////////////////////////////////////////////

bool EntropyMinimizer::performAuditoryPreprocessing()
{

    // Sécurité pour le mode statique ou si le hook du plugin n'a pas été appelé.
    // En mode DLL, le manager est normalement prêt dès le chargement du plugin.
    EntropyEvaluatorManager::getInstance();

#if CONFIG_ENABLE_XMGRACE
    for (int k=0; k < mNumberOfKeys; ++k) writeSpectrum(k,"before");
#endif // CONFIG_ENABLE_XMGRACE

    LogI("EntropyMinimizerV2: start auditory preprocessing");
    AuditoryPreprocessing AP(mPiano);

    // V2 (cahier des charges 1.3): transmission de breakKeyIndex depuis les
    // paramètres de l'algorithme vers le prétraitement. 0 = auto, c'est-à-dire
    // utiliser numberOfBassKeys du piano (comportement par défaut).
    if (mParameters and mParameters->hasIntParameter("breakKeyIndex"))
    {
        const int bk = mParameters->getIntParameter("breakKeyIndex");
        LogD("EntropyMinimizerV2: breakKeyIndex from XML = %d (0 = auto)", bk);
        AP.setBreakKeyIndex(bk);
    }

    // V2 (cahier des charges 1.3): transmission de inharmonicityPolicy.
    // "replace" = 0 (ancien comportement, remplacement systématique),
    // "keep"    = 1 (défaut, conserver B mesuré sauf B <= 0).
    // NB : le XML fournit une chaîne ; on accepte aussi un int pour
    // rétro-compatibilité avec d'anciens .xml modifiés à la main.
    if (mParameters and mParameters->hasStringParameter("inharmonicityPolicy"))
    {
        const std::string pol = mParameters->getStringParameter("inharmonicityPolicy");
        const int policy = (pol == "replace") ? 0 : 1;
        LogD("EntropyMinimizerV2: inharmonicityPolicy from XML = '%s' -> %d",
             pol.c_str(), policy);
        AP.setInharmonicityPolicy(policy);
    }
    else if (mParameters and mParameters->hasIntParameter("inharmonicityPolicy"))
    {
        const int policy = mParameters->getIntParameter("inharmonicityPolicy");
        LogD("EntropyMinimizerV2: inharmonicityPolicy (int) = %d", policy);
        AP.setInharmonicityPolicy(policy);
    }
    else
    {
        LogD("EntropyMinimizerV2: inharmonicityPolicy absent -> défaut 'keep' (1)");
    }

    // V2 (cahier des charges 1.4): transmission de highFrequencyPeaksPolicy.
// "complement" = 2 (défaut V2 : max(mesuré, synthétique) au-dessus de 5 kHz),
// "off"        = 1 (ne rien faire),
// "legacy"     = 0 (écrasement, annule A4 : bug C6).
// NB : le XML fournit une chaîne ; on accepte aussi un int pour
// rétro-compatibilité avec d'anciens .xml modifiés à la main.
    if (mParameters and mParameters->hasStringParameter("highFrequencyPeaksPolicy"))
    {
        const std::string pol = mParameters->getStringParameter("highFrequencyPeaksPolicy");
        int policy = 2;
        if (pol == "off")         policy = 1;
        else if (pol == "legacy") policy = 0;
        else if (pol == "t4") policy = 3;
        else if (pol == "filtered") policy = 4;
        else if (pol == "filtered_t4") policy = 5;
        else if (pol == "progressive") policy = 6;
        else if (pol == "progressive_t4") policy = 7;
        else if (pol != "complement")
        {
            LogW("EntropyMinimizerV2: highFrequencyPeaksPolicy '%s' inconnue, "
                "repli sur 'complement' (2)", pol.c_str());
        }
        LogD("EntropyMinimizerV2: highFrequencyPeaksPolicy from XML = '%s' -> %d",
            pol.c_str(), policy);
        AP.setHighFrequencyPeaksPolicy(policy);
    }
    else if (mParameters and mParameters->hasIntParameter("highFrequencyPeaksPolicy"))
    {
        const int policy = mParameters->getIntParameter("highFrequencyPeaksPolicy");
        LogD("EntropyMinimizerV2: highFrequencyPeaksPolicy (int) = %d", policy);
        AP.setHighFrequencyPeaksPolicy(policy);
    }
    else
    {
        LogD("EntropyMinimizerV2: highFrequencyPeaksPolicy absent -> défaut 'complement' (2)");
    }

    if (not AP.checkDataConsistency()) return false;

    // Conserver les spectres d'entrée : le prétraitement moteur les modifie,
    // alors que H_commun doit toujours repartir des données brutes du .ept.
    std::vector<Key::SpectrumType> rawSpectra;
    rawSpectra.reserve(mNumberOfKeys);
    for (const auto& key : mKeys) rawSpectra.push_back(key.getSpectrum());

    const double t4Weight = mParameters && mParameters->hasDoubleParameter("t4Weight")
        ? mParameters->getDoubleParameter("t4Weight") : 0.20;
    AP.setT4Options(t4Weight, mUpperCutoff);
    const bool bassPartialsEnabled = mParameters && mParameters->hasStringParameter("bassLowPartialsPolicy")
        && mParameters->getStringParameter("bassLowPartialsPolicy") == "inject_n13";
    const auto bassOption = [this](const char* id, double fallback)
    {
        return mParameters && mParameters->hasDoubleParameter(id) ? mParameters->getDoubleParameter(id) : fallback;
    };
    const double bassWeight = bassOption("bassLowPartialsWeight", 0.20);
    const double bassExponent = bassOption("bassLowPartialsExponent", 1.4);
    const double bassThreshold = bassOption("bassLowPartialsRawRatioThreshold", 0.20);
    AP.setBassLowPartialsOptions(bassPartialsEnabled, bassWeight, bassExponent, bassThreshold);
    const std::string bassPartialProfile = mParameters && mParameters->hasStringParameter("bassPartialWeightProfile")
        ? mParameters->getStringParameter("bassPartialWeightProfile")
        : "0.10,0.14,0.20,0.31,0.50,0.80,1.00,0.80,0.50,0.31,0.20,0.14,0.10,0.08,0.06,0.05,0.04,0.03,0.03,0.02";
    AP.setBassPartialWeightProfile(bassPartialProfile);
    const std::string bassPartialScope = mParameters && mParameters->hasStringParameter("bassPartialScope")
        ? mParameters->getStringParameter("bassPartialScope") : "break";
    AP.setBassPartialScope(bassPartialScope);
    if (AP.getHighFrequencyPeaksPolicy() == 3 || AP.getHighFrequencyPeaksPolicy() == 5 || AP.getHighFrequencyPeaksPolicy() == 7 || bassPartialsEnabled)
        AP.captureRawFundamentalFractions(rawSpectra);

    // L'extrapolation de B invalide le cache via setMeasuredInharmonicity().
    // Le sauvegarder temporairement permet de le valider avec le B effectif.
    std::vector<Key::SpectrumType> cachedSpectrumSnapshots(mNumberOfKeys);
    std::vector<std::string> cachedSignatureSnapshots(mNumberOfKeys);
    for (int k = 0; k < mNumberOfKeys; ++k)
    {
        const Key& key = mKeys[k];
        if (key.hasSpectrumCalculate())
        {
            cachedSpectrumSnapshots[k] = key.getSpectrumCalculate();
            cachedSignatureSnapshots[k] = key.getSpectrumCalculateSignature();
        }
    }

    LogI("EntropyMinimizerV2: Extrapolate missing inharmonicity values");
    // V2 (1.3): log de la valeur effective de breakKeyIndex (auto ou surchargée)
    LogD("EntropyMinimizerV2: effective breakKeyIndex = %d (0 = auto -> numberOfBassKeys)",
        mParameters and mParameters->hasIntParameter("breakKeyIndex")
        ? mParameters->getIntParameter("breakKeyIndex") : 0);
    AP.extrapolateInharmonicity();
    mBForCurve = AP.getSmoothedInharmonicity();   // V2 (1.3): B lisse pour la courbe initiale
    for (int k = 0; k < mNumberOfKeys; ++k)
    {
        if (!cachedSpectrumSnapshots[k].empty())
        {
            mKeys[k].setSpectrumCalculate(cachedSpectrumSnapshots[k]);
            mKeys[k].setSpectrumCalculateSignature(cachedSignatureSnapshots[k]);
        }
    }
    if (cancelThread()) return false;

    // Valider le cache avant les opérations coûteuses. La signature est
    // calculée sur le spectre brut et le B effectif après extrapolation.
    std::vector<bool> spectrumCalculateNeedsProcessing(mNumberOfKeys, true);
    std::vector<std::string> spectrumCalculateSignatures(mNumberOfKeys);
    for (int k = 0; k < mNumberOfKeys; ++k)
    {
        Key& key = mKeys[k];
        spectrumCalculateSignatures[k] = AP.computeSpectrumCalculateSignature(k);
        if (key.hasSpectrumCalculate()
            && key.getSpectrumCalculateSignature() == spectrumCalculateSignatures[k])
        {
            key.getSpectrum() = key.getSpectrumCalculate();
            spectrumCalculateNeedsProcessing[k] = false;
            LogD("Key %d: spectrumcalculate réutilisé (signature=%s)",
                k, spectrumCalculateSignatures[k].c_str());
        }
    }

    LogI("EntropyMinimizer: Normalize spectra ");
    for (int k = 0; k < mNumberOfKeys; ++k)
    {
        if (!spectrumCalculateNeedsProcessing[k]) continue;
        auto& key = mKeys[k];
        AP.normalizeSpectrum(key);
        showCalculationProgress(key,0,0.25);
        if (cancelThread()) return false;
    }

    LogI("EntropyMinimzer: Clean spectra ");
    for (int k = 0; k < mNumberOfKeys; ++k)
    {
        if (!spectrumCalculateNeedsProcessing[k]) continue;
        auto& key = mKeys[k];
        AP.cleanSpectrum(key);
        showCalculationProgress(key,0.25,0.25);
        if (cancelThread()) return false;
    }

    LogI("EntropyMinimizerV2: Cut low frequencies ");
    for (int k = 0; k < mNumberOfKeys; ++k)
    {
        if (!spectrumCalculateNeedsProcessing[k]) continue;
        auto& key = mKeys[k];
        AP.cutLowFrequencies(key);
        showCalculationProgress(key,0.5,0.25);
        if (cancelThread()) return false;
    }

    LogI("EntropyMinimzer: Apply SPLA filter");
    AP.initializeSPLAFilter();
    for (int k = 0; k < mNumberOfKeys; ++k)
    {
        if (!spectrumCalculateNeedsProcessing[k]) continue;
        auto& key = mKeys[k];
        SpectrumType &spectrum = key.getSpectrum();
        AP.convertToSPLA(spectrum);
        showCalculationProgress(key,0.75,0.25);
        if (cancelThread()) return false;
    }

#if CONFIG_ENABLE_XMGRACE
    std::ofstream os("0-measured-inharmonicity.dat");
    for (int k=0; k < mNumberOfKeys; ++k)
        os << k << " " << mKeys[k].getMeasuredInharmonicity() << std::endl;
    os.close();
    os.open("0-extrapolated-inharmonicity.dat");
    for (int k=0; k < mNumberOfKeys; ++k)
        os << k << " " << mKeys[k].getMeasuredInharmonicity() << std::endl;
    os.close();
#endif // CONFIG_ENABLE_XMGRACE

    LogI("EntropyMinimizerV2: Amend high-frequency spectral lines");
    AP.improveBassLowPartials(&spectrumCalculateNeedsProcessing);
    AP.applyBassPartialWeights(&spectrumCalculateNeedsProcessing);
    AP.improveHighFrequencyPeaks(&spectrumCalculateNeedsProcessing);

    LogI("EntropyMinimizerV2: Mollify spectral lines");

    // Enregistrer les résultats nouvellement calculés avant mollification.
    for (int k = 0; k < mNumberOfKeys; ++k)
    {
        if (!spectrumCalculateNeedsProcessing[k]) continue;
        Key& key = mKeys[k];
        key.setSpectrumCalculate(key.getSpectrum());
        key.setSpectrumCalculateSignature(spectrumCalculateSignatures[k]);
        LogD("Key %d: spectrumcalculate calculé (signature=%s)",
            k, spectrumCalculateSignatures[k].c_str());
    }

    // H_moteur reprend ces résultats cachés et ne refait que la mollification.
    // H_commun reste calculé depuis les spectres bruts selon sa chaîne dédiée.
    bool evaluatorPreparedMoteur = false;
    {
        EntropyEvaluator evaluator(mPiano);
        EntropyEvaluator::Parameters evalParams;
        // Reprendre les politiques déjà décodées depuis le XML dans AP.
        // Les paramètres de type "list" sont des chaînes (legacy/replace,
        // etc.) ; les relire ici comme des int rétablirait silencieusement
        // les défauts dans EntropyEvaluatorManager.
        evalParams.highFrequencyPeaksPolicy = AP.getHighFrequencyPeaksPolicy();
        evalParams.t4Weight = mParameters && mParameters->hasDoubleParameter("t4Weight")
            ? mParameters->getDoubleParameter("t4Weight") : 0.20;
        evalParams.bassLowPartialsEnabled = bassPartialsEnabled;
        evalParams.bassLowPartialsWeight = bassWeight;
        evalParams.bassLowPartialsExponent = bassExponent;
        evalParams.bassLowPartialsRawRatioThreshold = bassThreshold;
        evalParams.bassPartialWeightProfile = bassPartialProfile;
        evalParams.bassPartialScope = bassPartialScope;
        evalParams.inharmonicityPolicy = AP.getInharmonicityPolicy();
        evalParams.breakKeyIndex = mParameters->hasIntParameter("breakKeyIndex")
            ? mParameters->getIntParameter("breakKeyIndex") : 0;
        evalParams.mollifierScale = mParameters->getDoubleParameter("scale");
        evalParams.maxBassWidth = mParameters->getDoubleParameter("maxBassWidth");
        evalParams.upperCutoffHz = mParameters->hasDoubleParameter("upperCutoffHz")
            ? mParameters->getDoubleParameter("upperCutoffHz") : 8000.0;
        evalParams.breakAttenuation = mParameters->hasDoubleParameter("breakAttenuation")
            ? mParameters->getDoubleParameter("breakAttenuation") : 0.1;
        const auto extraTransitions = curvatureTransitions(0);
        evalParams.extraCurvatureBreak1 = extraTransitions.first;
        evalParams.extraCurvatureBreak2 = extraTransitions.second;
        LogI("Curvature transitions: extra indices=%d,%d, weight=%.3f (0=disabled)",
            extraTransitions.first, extraTransitions.second, extraTransitions.alpha);

        // Synchronise les paramètres utilisés par le bouton Évaluer avec le
        // moteur effectivement lancé.
        EntropyEvaluatorManager::getInstance().setParameters(evalParams);

        std::vector<Key::SpectrumType> cachedSpectra;
        cachedSpectra.reserve(mNumberOfKeys);
        for (const auto& key : mKeys)
            cachedSpectra.push_back(key.getSpectrumCalculate());

        if (!evaluator.prepare(evalParams, &cachedSpectra, &rawSpectra)) {
            LogW("EntropyMinimizerV2: EntropyEvaluator::prepare a échoué");
        }
        else
        {
            mMoteurSpectra = evaluator.getMoteurSpectra();
            mMoteurSpectraCalculate = evaluator.getMoteurSpectraCalculate();
            mCommunSpectra = evaluator.getCommunSpectra();
            mCommunSpectraCalculate = evaluator.getCommunSpectraCalculate();
            evaluatorPreparedMoteur = mMoteurSpectra.size() == static_cast<size_t>(mNumberOfKeys);
            LogI("EntropyMinimizerV2: H_moteur et H_commun préparés (%d touches)",
                static_cast<int>(mCommunSpectra.size()));
        }
    }


    double mollifierScale = mParameters->getDoubleParameter("scale");
    double maxBassWidth = mParameters->getDoubleParameter("maxBassWidth");
    LogD("EntropyMinimizerV2: mollifierScale = %f, maxBassWidth = %f",
        mollifierScale, maxBassWidth);
    for (int k = 0; k < mNumberOfKeys; ++k)
    {
        if (evaluatorPreparedMoteur
            && mMoteurSpectra[k].size() == Key::NumberOfBins) {
            mKeys[k].getSpectrum() = mMoteurSpectra[k];
        } else {
            // Secours si la préparation de l'évaluateur n'a pas produit le spectre.
            AP.applyMollifier(mKeys[k], mollifierScale, maxBassWidth);
        }
        showCalculationProgress(mKeys[k], 0, 1);
        if (cancelThread()) return false;
    }

    // V2 (1.5): après applyMollifier, key.getSpectrum() est le spectre mollifié.
    // key.getSpectrumCalculate() est le spectre avant mollification.
    // Pour 3.5 (multi-échelle) et 2.4 (H_rec), on utilise getSpectrumCalculate().
    //
    // Exemple pour 3.5 (à implémenter plus tard) :
    //   for (auto &key : mKeys) {
    //       key.setSpectrum(key.getSpectrumCalculate());  // restaurer
    //       AP.applyMollifier(key, newScale, maxBassWidth);  // remollifier
    //   }


#if CONFIG_ENABLE_XMGRACE
    for (int k=0; k < mNumberOfKeys; ++k) writeSpectrum(k,"final");
#endif // CONFIG_ENABLE_XMGRACE

    std::vector<const Key::SpectrumType*> bankSources;
    bankSources.reserve(static_cast<size_t>(mNumberOfKeys));
    mRecordedPitches.resize(static_cast<size_t>(mNumberOfKeys));
    for (int k = 0; k < mNumberOfKeys; ++k)
    {
        bankSources.push_back(&mKeys[k].getSpectrumCalculate());
        const double f = mKeys[k].getRecordedFrequency();
        mRecordedPitches[static_cast<size_t>(k)] = f > 0.0 ? getRecordedPitchET440(k) : 0.0;
    }
    if (!mSearch.bank.build(bankSources, mRecordedPitches, mollifierScale, maxBassWidth))
    {
        LogW("EntropyMinimizerV2: impossible de construire KeyShiftBank");
        return false;
    }
    mSearch.accumulator.initialize(NumberOfBins, mLowerCutoff, mUpperCutoff);
    LogI("EntropyMinimizerV2: KeyShiftBank construit (%d touches, 10 phases)", mNumberOfKeys);

    showCalculationProgress(0);
    LogI("EntropyMinimizerV2: Stop auditory preprocessing");
    return true;
}



//-----------------------------------------------------------------------------
//                     Update the displayed tuning curve
//-----------------------------------------------------------------------------

///////////////////////////////////////////////////////////////////////////////
/// \brief Update the tuning curve for a given key number
///
/// This function translates the actual mSearch.pitch value into the corresponding
/// frequency, stores the value in the local piano copy mPiano and sends a
/// message that the tuning curve has to be redrawn.
/// \param keynumber : Number of the key to be updated
///////////////////////////////////////////////////////////////////////////////

void EntropyMinimizer::updateTuningcurve (int keynumber)
{
    EptAssert (keynumber>=0 and keynumber<mNumberOfKeys,"Range of keynumber");
    double f = mPiano.getDefiningTempFrequency(keynumber, mSearch.pitch[keynumber],440);
    updateTuningCurve(keynumber, f);
}


///////////////////////////////////////////////////////////////////////////////
/// \brief Update the entire tuning curve
///
/// This function translates the all mSearch.pitch values into the corresponding
/// frequencies, stores the values in the local piano copy mPiano and sends a
/// sequence of messages that the tuning curve has to be redrawn.
///////////////////////////////////////////////////////////////////////////////

void EntropyMinimizer::updateTuningcurve ()
{
    for (int keynumber = 0; keynumber < mNumberOfKeys; ++keynumber)
        updateTuningcurve(keynumber);
}

void EntropyMinimizer::updateTuningcurve(const std::vector<double>& pitches)
{
    EptAssert(pitches.size() == static_cast<size_t>(mNumberOfKeys),
        "Tuning curve pitch count does not match the keyboard");
    for (int keynumber = 0; keynumber < mNumberOfKeys; ++keynumber)
    {
        const double frequency = mPiano.getDefiningTempFrequency(
            keynumber, pitches[static_cast<size_t>(keynumber)], 440.0);
        if (std::abs(frequency - mKeyboard[keynumber].getComputedFrequency()) > 1e-9)
            updateTuningCurve(keynumber, frequency);
    }
}


//-----------------------------------------------------------------------------
//       Clear the accumulator as well as the intensities and pitches
//-----------------------------------------------------------------------------

void EntropyMinimizer:: clear()
{
    mSearch.accumulator.initialize(NumberOfBins, mLowerCutoff, mUpperCutoff);
    mSearch.pitch.assign(mNumberOfKeys,0);
    mInitialPitch.assign(mNumberOfKeys,0);
}


//-----------------------------------------------------------------------------
//                   Truncate logspectrum at the cutoffs
//-----------------------------------------------------------------------------

///////////////////////////////////////////////////////////////////////////////
/// \brief  Truncate logspectrum at the cutoffs and return an element.
/// \param spectrum : Logarithmically binned spectrum.
/// \param m : Index of the element to be returned.
///////////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------------
//                     Add spectrum to the accumulator
//-----------------------------------------------------------------------------

///////////////////////////////////////////////////////////////////////////////
/// \brief Add or subtract a spectrum to the accumulator.
///
/// Since the entropy is computed from the accumulator, the accmulator values
/// have a probability interpretation. Therfore, spectra should be added
/// \param spectrum : Logarithmic spectrum
/// \param shift : number of bins by which the spectrum is shifted
/// \param intensity : weight at wich the spectrum is added (+) or subtracted (-).
///////////////////////////////////////////////////////////////////////////////

void EntropyMinimizer::addToAccumulator(int keynumber, double pitch, double intensity)
{
    EptAssert(keynumber >= 0 && keynumber < mNumberOfKeys, "Range of parameter key");
    int q = 0;
    const auto& sparse = mSearch.bank.spectrumForPitch(keynumber, pitch,
        mRecordedPitches[static_cast<size_t>(keynumber)], q);
    mSearch.accumulator.add(sparse, q, intensity);
}


//-----------------------------------------------------------------------------
//     Modify a spectral component in the accumulator, keeping the norm
//-----------------------------------------------------------------------------

void EntropyMinimizer::modifySpectralComponent (int keynumber,
                                                double pitch)
{
    EptAssert(keynumber>=0 and keynumber<mNumberOfKeys,"Range of parameter key");

    addToAccumulator(keynumber, mSearch.pitch[keynumber], -1.0);
    addToAccumulator(keynumber, pitch, 1.0);
    mSearch.pitch[keynumber] = pitch;
}


//-----------------------------------------------------------------------------
//                          Set all spectral components
//-----------------------------------------------------------------------------

void EntropyMinimizer::setAllSpectralComponents ()
{
    (void)mSearch.accumulator.rebuild(mSearch.bank, mSearch.pitch, mRecordedPitches);
}

//-----------------------------------------------------------------------------
//          V2 (2.4): setAllSpectralComponents pour H_commun
//-----------------------------------------------------------------------------

void EntropyMinimizer::setAllSpectralComponentsCommun()
{
    mAccumulatorCommun.assign(NumberOfBins, 0);
    for (int k = 0; k < mNumberOfKeys; ++k)
    {
        const double delta = mSearch.pitch[k] - getRecordedPitchET440(k);
        int q = static_cast<int>(std::floor(delta));
        double phi = delta - q;
        if (phi >= 1.0 - 1e-12) { ++q; phi = 0.0; }
        if (phi < 1e-12) phi = 0.0;
        SpectrumType spectrum;
        if (mCommunSpectraCalculate.size() == static_cast<size_t>(mNumberOfKeys))
            spectrum = AuditoryPreprocessing::computeShiftedMollifiedSpectrum(
                mCommunSpectraCalculate[k], q, phi, 1.0, 1e9);
        else
        {
            spectrum = mCommunSpectra[k];
            SpectrumType translated(static_cast<size_t>(NumberOfBins), 0.0);
            const int integerShift = static_cast<int>(std::llround(delta));
            for (int m = 0; m < NumberOfBins; ++m)
            {
                const int src = m - integerShift;
                if (src >= 0 && src < NumberOfBins) translated[m] = spectrum[src];
            }
            spectrum.swap(translated);
        }
        for (int m = 0; m < NumberOfBins; ++m)
        {
            mAccumulatorCommun[m] += spectrum[m];
        }
    }
}

//-----------------------------------------------------------------------------
//          V2 (2.4): computeEntropy pour H_commun
//-----------------------------------------------------------------------------

double EntropyMinimizer::computeEntropyCommun()
{
    SpectrumType copy(mAccumulatorCommun);
    MathTools::normalize(copy);
    return MathTools::computeEntropy(copy);
}

//-----------------------------------------------------------------------------
//              Compute initial condition of the tuning curve
//-----------------------------------------------------------------------------

///////////////////////////////////////////////////////////////////////////////
/// \brief  Compute initial condition of the tuning curve
///
/// As described in the original publication, the Monte Carlo minimization
/// algorithm could in principle start with a flat (equal temperament) tuning
/// curve. However, starting with a flat curve involves the risk that the
/// algorithm finds false minima (for example, a deviation of -50 cent instead
/// of +50 cent which is of course also a valid solution). To prevent the
/// algorithm from running into false minima, we implemented several additional
/// features. In particular, we start out from an approximate tuning curve
/// which already shows the expected stretch. This curve is computed by first
/// defining a linear section between A3 and A5 and then extending this
/// curve to both sides by matching selected higher partials. The selection
/// of the partials and their weight differs on both sides. Note that
/// possible errors do not play a role at this point because they are
/// elimiated by the subsequent Monte Carlo procedure.
///////////////////////////////////////////////////////////////////////////////

void EntropyMinimizer::ComputeInitialTuningCurve (bool updateDisplay)
{
    clear();
    double progress = 0;

    // For the computation we need at least two octaves to both sides of A4:
    if (mKeyNumberOfA4<=13 or mNumberOfKeys-mKeyNumberOfA4<=13) return;

    // Return the measured (and extrapolated) inharmonicity B:
    // V2 (1.3): B lisse (voir AuditoryPreprocessing::extrapolateInharmonicity),
    // car la courbe iterative k-12 -> k propage les irregularites de B.
    auto B = [this] (int keynumber)
    {
        return (static_cast<int>(mBForCurve.size()) == mNumberOfKeys)
                ? mBForCurve[keynumber]
                : mKeys[keynumber].getMeasuredInharmonicity();
    };

    #if CONFIG_ENABLE_XMGRACE
        qDebug() << "=== B V2 ==="
            << "A4 =" << mKeyNumberOfA4
            << "Keys =" << mNumberOfKeys;

        for (int k = 0; k < mNumberOfKeys; ++k)
        {
            qDebug().noquote()
                << QString("B_V2,%1,%2")
                .arg(k)
                .arg(B(k), 0, 'g', 12);
        }
    #endif

    // Compute the expected stretch deviation of the n_th partial of a given key:
    auto cents = [B] (int keynumber, int n)
    { return 600.0  / MathTools::LOG2 * log((1+n*n*B(keynumber))/(1+B(keynumber))); };

    // Helper function to set a new tuning curve value
    auto setValue = [this,&progress,updateDisplay](int k, double value)
    {
        if (updateDisplay) msleep(20);
        mInitialPitch[k] = value;
        mSearch.pitch[k] = std::round(value * 10.0) / 10.0;
        if (updateDisplay) updateTuningcurve(k);
        progress += 1.0 / mNumberOfKeys;
        showCalculationProgress(progress);
    };

    // Define a linear section of the curve in the middle
    int numberA3 = mKeyNumberOfA4-12;
    int numberA4 = mKeyNumberOfA4;
    int numberA5 = mKeyNumberOfA4+12;
    double pitchA5 = cents(numberA4,2);
    double pitchA3 = cents(numberA4,2)-cents(numberA3,4);
    for (int k=numberA3; k<mKeyNumberOfA4; ++k)    setValue(k,pitchA3*(mKeyNumberOfA4-k)/12.0);
    for (int k=mKeyNumberOfA4+1; k<=numberA5; ++k) setValue(k,pitchA5*(k-mKeyNumberOfA4)/12.0);

    // Extend curve to the right by iteration:
    for (int k=numberA5+1; k<mNumberOfKeys; k++)
    {
        double pitch42 = mInitialPitch[k-12] + cents(k-12,4) -cents(k,2);
        double pitch21 = mInitialPitch[k-12] + cents(k-12,2);
        setValue(k,0.3*pitch42 + 0.7*pitch21);
    }

    // Extend the curve to the left by iteration:
    const bool legacyBass = mParameters && mParameters->hasStringParameter("initialBassMethod")
        && mParameters->getStringParameter("initialBassMethod") == "legacy";
    for (int k=numberA3-1; k>=0; k--)
    {
        double pitch63 = mInitialPitch[k+12] + cents(k+12,3) -cents(k,6);
        double bassAlternative = legacyBass
            ? mInitialPitch[k+12] + cents(k+12,5) - cents(k,10)
            : mInitialPitch[k+12] + cents(k+12,4) - cents(k,8);
        double fraction = 1.0*k/numberA3;
        setValue(k,pitch63*fraction+bassAlternative*(1-fraction));
    }

    // ===== DIAGNOSTIC TEMPORAIRE : chaîne d'extension à droite =====
    #if CONFIG_ENABLE_XMGRACE
        for (int k = 60; k < mNumberOfKeys; ++k)
        {
            const double Bk = mKeys[k].getMeasuredInharmonicity();
            LogI("DIAG ComputeInitial: key=%d B=%.6e cents2=%.3f cents4=%.3f "
                "mInitialPitch=%.3f mSearch.pitch=%.1f tolerance=%.3f",
                k, Bk, cents(k, 2), cents(k, 4),
                mInitialPitch[k], mSearch.pitch[k], getTolerance(k));
        }
    #endif
    // ==============================================================
}


//-----------------------------------------------------------------------------
//   Define a heuristic function for the allowed tolerance during Monte Carlo
//-----------------------------------------------------------------------------

///////////////////////////////////////////////////////////////////////////////
/// \brief Allowed tolerance of the tuning curve during the Monte Carlo process
///
/// In order to avoid false minima, we further restrict the allowed range of
/// the tuning curve. This function returns the allowed tolerance in cents
/// around the initial condition defined above. It is defined heuristically.
/// \param keynumber : Number of the key
///////////////////////////////////////////////////////////////////////////////

double EntropyMinimizer::getTolerance (int keynumber)
{
    if (mFrozenSearchInputs && keynumber >= 0
        && static_cast<size_t>(keynumber) < mFrozenSearchInputs->tolerances.size())
        return mFrozenSearchInputs->tolerances[static_cast<size_t>(keynumber)];
    const double toleranceA0 = 30;
    const double toleranceA2 = 15;
    const double toleranceA4 = 5;
    const double toleranceA6 = 15;
    const double toleranceA7 = 30;

    auto f = [toleranceA4] (double a, double b, double k)
    { return toleranceA4 + a*k*k + b*k*k*k; };

    const double a1 = (-toleranceA0+8*toleranceA2-7*toleranceA4)/2304.0;
    const double b1 = (-toleranceA0+4*toleranceA2-3*toleranceA4)/55296.0;
    const double a2 = (-19*toleranceA4+27*toleranceA6-8*toleranceA7)/5184.0;
    const double b2 = (5*toleranceA4-9*toleranceA6+4*toleranceA7)/62208.0;
    int dkey = keynumber - mKeyNumberOfA4;
    double toleranceScale = 1.0;
    if (mParameters && mParameters->hasDoubleParameter("toleranceScale"))
    {
        const double configured = mParameters->getDoubleParameter("toleranceScale");
        if (std::isfinite(configured) && configured > 0.0) toleranceScale = configured;
    }
    return toleranceScale * (dkey<0 ? f(a1,b1,dkey) : f(a2,b2,dkey));

}

void EntropyMinimizer::freezeSearchInputs()
{
    // Read the piano and the run's parameter copy once, before optimization.
    mFrozenSearchInputs.reset();
    auto inputs = std::make_unique<FrozenSearchInputs>();
    const auto& keyboard = mPiano.getKeyboard();
    inputs->bassKeys = keyboard.getNumberOfBassKeys();
    inputs->breakKey = inputs->bassKeys;
    if (mParameters && mParameters->hasIntParameter("breakKeyIndex"))
    {
        const int configured = mParameters->getIntParameter("breakKeyIndex");
        if (configured > 0) inputs->breakKey = configured;
    }
    inputs->firstTransition = keyboard.getFirstCurvatureBreak();
    inputs->secondTransition = keyboard.getTrebleCurvatureBreak();
    inputs->anchorWeight = bassAnchorWeight();
    inputs->transitionMode = mParameters && mParameters->hasStringParameter("extraCurvatureTransitions")
        ? mParameters->getStringParameter("extraCurvatureTransitions") : "both";
    inputs->breakAttenuation = mParameters && mParameters->hasDoubleParameter("breakAttenuation")
        ? mParameters->getDoubleParameter("breakAttenuation") : 0.1;
    inputs->tolerances.reserve(static_cast<size_t>(mNumberOfKeys));
    inputs->equalTemperamentBins.reserve(static_cast<size_t>(mNumberOfKeys));
    for (int k = 0; k < mNumberOfKeys; ++k)
    {
        inputs->tolerances.push_back(getTolerance(k));
        inputs->equalTemperamentBins.push_back(ftom(mPiano.getEqualTempFrequency(k, 0.0, 440.0)));
    }
    mFrozenSearchInputs = std::move(inputs);
}

int EntropyMinimizer::searchBreakKey() const
{
    if (mFrozenSearchInputs) return mFrozenSearchInputs->breakKey;
    int key = mPiano.getKeyboard().getNumberOfBassKeys();
    if (mParameters && mParameters->hasIntParameter("breakKeyIndex"))
    {
        const int configured = mParameters->getIntParameter("breakKeyIndex");
        if (configured > 0) key = configured;
    }
    return key;
}

int EntropyMinimizer::bassAnchorEnd() const
{
    if (mFrozenSearchInputs) return std::max(0, std::min(mNumberOfKeys, mFrozenSearchInputs->breakKey));
    int end = mPiano.getKeyboard().getNumberOfBassKeys();
    if (mParameters && mParameters->hasIntParameter("breakKeyIndex"))
    {
        const int configured = mParameters->getIntParameter("breakKeyIndex");
        if (configured > 0) end = configured;
    }
    return std::max(0, std::min(mNumberOfKeys, end));
}

double EntropyMinimizer::bassAnchorWeight() const
{
    if (mFrozenSearchInputs) return mFrozenSearchInputs->anchorWeight;
    const double weight = mParameters && mParameters->hasDoubleParameter("bassAnchorWeight")
        ? mParameters->getDoubleParameter("bassAnchorWeight") : 0.000002;
    return std::isfinite(weight) ? std::max(0.0, weight) : 0.0;
}

double EntropyMinimizer::computeBassAnchorPenalty(const std::vector<double>& pitches,
    const std::vector<unsigned char>& active) const
{
    const int end = std::min(bassAnchorEnd(), static_cast<int>(std::min(pitches.size(), mInitialPitch.size())));
    double sum = 0.0;
    for (int k = 0; k < end; ++k)
    {
        if (active.size() == pitches.size() && !active[static_cast<size_t>(k)]) continue;
        const double delta = pitches[static_cast<size_t>(k)] - mInitialPitch[static_cast<size_t>(k)];
        sum += delta * delta;
    }
    return sum;
}

double EntropyMinimizer::computeObjective(double h, double r, double lambda,
    const std::vector<double>& pitches, const std::vector<unsigned char>& active) const
{
    const double weight = bassAnchorWeight();
    return h + lambda * r + (weight > 0.0 ? weight * computeBassAnchorPenalty(pitches, active) : 0.0);
}

CurvatureTransitions EntropyMinimizer::curvatureTransitions(int breakKey) const
{
    if (mFrozenSearchInputs)
    {
        const auto& inputs = *mFrozenSearchInputs;
        const int first = inputs.firstTransition;
        const int second = inputs.secondTransition;
        return makeCurvatureTransitions(breakKey, curvatureTransitionMode(inputs.transitionMode),
            first > 0 && first < mNumberOfKeys ? first : 0,
            second > 0 && second < mNumberOfKeys ? second : 0, inputs.breakAttenuation);
    }
    const std::string mode = mParameters && mParameters->hasStringParameter("extraCurvatureTransitions")
        ? mParameters->getStringParameter("extraCurvatureTransitions") : "both";
    const int first = mPiano.getKeyboard().getFirstCurvatureBreak();
    const int second = mPiano.getKeyboard().getTrebleCurvatureBreak();
    const double alpha = mParameters && mParameters->hasDoubleParameter("breakAttenuation")
        ? mParameters->getDoubleParameter("breakAttenuation") : 0.1;
    return makeCurvatureTransitions(breakKey, curvatureTransitionMode(mode),
        first > 0 && first < mNumberOfKeys ? first : 0,
        second > 0 && second < mNumberOfKeys ? second : 0, alpha);
}

double EntropyMinimizer::computeCurvaturePenalty(
    const std::vector<double>& pitches, const std::vector<unsigned char>& active) const
{
    if (pitches.size() < 3) return 0.0;
    int breakKey = searchBreakKey();
    breakKey = std::max(1, std::min(static_cast<int>(pitches.size()) - 1, breakKey));
    const auto transitions = curvatureTransitions(breakKey);

    double result = 0.0;
    for (int center = 1; center + 1 < static_cast<int>(pitches.size()); ++center)
    {
        if (active.size() == pitches.size()
            && (!active[static_cast<size_t>(center - 1)]
                || !active[static_cast<size_t>(center)]
                || !active[static_cast<size_t>(center + 1)]))
            continue;
        const double weight = transitions.weight(center);
        const double secondDifference = pitches[static_cast<size_t>(center + 1)]
            - 2.0 * pitches[static_cast<size_t>(center)]
            + pitches[static_cast<size_t>(center - 1)];
        result += weight * secondDifference * secondDifference;
    }
    return result;
}

void EntropyMinimizer::rebuildAccumulatorFor(
    const std::vector<double>& pitches, const std::vector<unsigned char>& active)
{
    mSearch.accumulator.clear();
    for (int key = 0; key < mNumberOfKeys; ++key)
    {
        if (active.size() == pitches.size() && !active[static_cast<size_t>(key)]) continue;
        int shift = 0;
        const auto& spectrum = mSearch.bank.spectrumForPitch(
            key, pitches[static_cast<size_t>(key)], mRecordedPitches[static_cast<size_t>(key)], shift);
        mSearch.accumulator.add(spectrum, shift);
    }
}

bool EntropyMinimizer::optimizePass(std::vector<double>& pitches,
    const std::vector<unsigned char>& active, double lambda, double windowCents,
    double mollifierScale, int maxNoGainCycles,
    std::chrono::steady_clock::time_point deadline,
    double& entropy, double& curvature,
    const std::function<void()>& progressTick, bool coordinatesOnly,
    int sweepOrder, int maxSweeps, double coordinateStep, const std::vector<unsigned char>* fixed)
{
    if (pitches.size() != static_cast<size_t>(mNumberOfKeys)) return false;
    if (fixed && fixed->size() != pitches.size()) return false;
    rebuildAccumulatorFor(pitches, active);
    entropy = mSearch.accumulator.entropy();
    curvature = computeCurvaturePenalty(pitches, active);
    const double improvementThreshold = 1e-10;
    const double tieTolerance = 1e-12;
    const double anchorWeight = bassAnchorWeight();
    const int anchorEnd = bassAnchorEnd();
    double anchor = anchorWeight > 0.0 ? anchorWeight * computeBassAnchorPenalty(pitches, active) : 0.0;
    auto score = [lambda](double h, double r, double a) { return h + lambda * r + a; };
    auto anchorAfterMove = [&](int key, double value)
    {
        if (anchorWeight <= 0.0 || key >= anchorEnd) return anchor;
        const size_t index = static_cast<size_t>(key);
        const double before = pitches[index] - mInitialPitch[index];
        const double after = value - mInitialPitch[index];
        return anchor + anchorWeight * (after * after - before * before);
    };
    auto fullAnchor = [&]()
    { return anchorWeight > 0.0 ? anchorWeight * computeBassAnchorPenalty(pitches, active) : 0.0; };
    auto activeKey = [&active, &pitches, fixed](int k)
    {
        const auto i = static_cast<size_t>(k);
        return (!fixed || !(*fixed)[i]) && (active.size() != pitches.size() || active[i] != 0);
    };
    auto inBounds = [this, &pitches](int k, double value)
    { return std::abs(value - mInitialPitch[static_cast<size_t>(k)]) <= getTolerance(k) + 1e-9; };
    auto curvatureAfterSingleMove = [&](int key, double value)
    {
        const int breakKey = searchBreakKey();
        const auto transitions = curvatureTransitions(breakKey);
        auto term = [&](int center, double replacement)
        {
            if (center < 1 || center + 1 >= mNumberOfKeys) return 0.0;
            if (active.size() == pitches.size()
                && (!active[static_cast<size_t>(center-1)] || !active[static_cast<size_t>(center)]
                    || !active[static_cast<size_t>(center+1)])) return 0.0;
            const double w = transitions.weight(center);
            auto at = [&](int index)
            { return index == key ? replacement : pitches[static_cast<size_t>(index)]; };
            const double d = at(center+1) - 2.0*at(center) + at(center-1);
            return w*d*d;
        };
        double delta = 0.0;
        for (int center = key-1; center <= key+1; ++center)
            delta += term(center, value) - term(center, pitches[static_cast<size_t>(key)]);
        return curvature + delta;
    };

    std::vector<int> order;
    order.reserve(static_cast<size_t>(mNumberOfKeys));
    std::vector<int> reverseOrder;
    if (sweepOrder == 5)
    {
        const int boundary = std::max(0, std::min(mNumberOfKeys, mPiano.getKeyboard().getNumberOfBassKeys()));
        for (int k = boundary; k < mNumberOfKeys; ++k) order.push_back(k);
        for (int k = boundary - 1; k >= 0; --k) order.push_back(k);
        for (int k = boundary - 1; k >= 0; --k) reverseOrder.push_back(k);
        for (int k = boundary; k < mNumberOfKeys; ++k) reverseOrder.push_back(k);
    }
    else for (int distance = 0; distance < mNumberOfKeys; ++distance)
    {
        const int below = mKeyNumberOfA4 - distance;
        const int above = mKeyNumberOfA4 + distance;
        if (below >= 0 && below != mKeyNumberOfA4) order.push_back(below);
        if (distance > 0 && above < mNumberOfKeys) order.push_back(above);
    }
    if (sweepOrder != 5) reverseOrder.assign(order.rbegin(), order.rend());

    const bool traceSweeps = mParameters && mParameters->hasStringParameter("traceSearchSweeps")
        && mParameters->getStringParameter("traceSearchSweeps") == "on";
    auto optimizeCoordinates = [&](double radius, bool singleSweep = false) -> bool
    {
        bool changedAny = false;
        double largestMove = 0.0, moveFrom = 0.0, moveTo = 0.0;
        int moveKey = -1;
        const std::vector<std::vector<int>> orders{order, reverseOrder};
        for (size_t scanIndex = 0; scanIndex < orders.size(); ++scanIndex)
        {
            if (singleSweep && scanIndex > 0) break;
            const auto& scan = orders[scanIndex];
            for (int key : scan)
            {
                if (terminateThread() || std::chrono::steady_clock::now() >= deadline) return changedAny;
                if (progressTick) progressTick();
                if (!activeKey(key) || key == mKeyNumberOfA4) continue;
                const size_t index = static_cast<size_t>(key);
                const double oldPitch = pitches[index];
                const double oldEntropy = entropy;
                const double oldCurvature = curvature;
                const double oldScore = score(oldEntropy, oldCurvature, anchor);
                int oldShift = 0;
                const auto& oldSpectrum = mSearch.bank.spectrumForPitch(
                    key, oldPitch, mRecordedPitches[index], oldShift);
                mSearch.accumulator.remove(oldSpectrum, oldShift);

                double bestPitch = oldPitch;
                double bestEntropy = oldEntropy;
                double bestCurvature = oldCurvature;
                double bestScore = oldScore;
                const double toleranceLow = mInitialPitch[index] - getTolerance(key);
                const double toleranceHigh = mInitialPitch[index] + getTolerance(key);
                const bool oldOutsideTolerance = oldPitch < toleranceLow - 1e-9 || oldPitch > toleranceHigh + 1e-9;
                const double lo = oldOutsideTolerance ? toleranceLow : std::max(toleranceLow, oldPitch - radius);
                const double hi = oldOutsideTolerance ? toleranceHigh : std::min(toleranceHigh, oldPitch + radius);
                const double origin = coordinateStep > 0.1 ? oldPitch : 0.0;
                const long long first = static_cast<long long>(std::ceil((lo-origin) / coordinateStep - 1e-8));
                const long long last = static_cast<long long>(std::floor((hi-origin) / coordinateStep + 1e-8));
                for (long long grid = first; grid <= last; ++grid)
                {
                    if (progressTick) progressTick();
                    const double candidate = origin + coordinateStep * static_cast<double>(grid);
                    if (!inBounds(key, candidate)) continue;
                    int shift = 0;
                    const auto& spectrum = mSearch.bank.spectrumForPitch(
                        key, candidate, mRecordedPitches[index], shift);
                    const double candidateEntropy = mSearch.accumulator.evaluateAddition(spectrum, shift);
                    const double candidateCurvature = curvatureAfterSingleMove(key, candidate);
                    const double candidateScore = score(candidateEntropy, candidateCurvature, anchorAfterMove(key, candidate));
                    if (candidateScore < bestScore - improvementThreshold
                        || (std::abs(candidateScore - bestScore) <= tieTolerance && candidate < bestPitch))
                    {
                        bestPitch = candidate;
                        bestEntropy = candidateEntropy;
                        bestCurvature = candidateCurvature;
                        bestScore = candidateScore;
                    }
                }

                const bool changed = bestPitch != oldPitch;
                const double committedPitch = changed ? bestPitch : oldPitch;
                int committedShift = 0;
                const auto& committedSpectrum = mSearch.bank.spectrumForPitch(
                    key, committedPitch, mRecordedPitches[index], committedShift);
                mSearch.accumulator.add(committedSpectrum, committedShift);
                if (changed)
                {
                    if (std::abs(bestPitch - oldPitch) > largestMove)
                    {
                        largestMove = std::abs(bestPitch - oldPitch);
                        moveKey = key;
                        moveFrom = oldPitch;
                        moveTo = bestPitch;
                    }
                    anchor = anchorAfterMove(key, bestPitch);
                    pitches[index] = bestPitch;
                    if (!fixed) { mSearch.pitch[index] = bestPitch; updateTuningcurve(key); }
                    entropy = bestEntropy;
                    curvature = bestCurvature;
                    changedAny = true;
                }
            }
        }
        if (traceSweeps)
            mSearch.sweepTrace.push_back({mSearch.sweepTraceContext, lambda, mollifierScale, radius,
                largestMove, moveKey, moveFrom, moveTo, entropy, curvature});
        return changedAny;
    };

    auto trySectionMove = [&](const std::vector<int>& keys, double delta) -> bool
    {
        if (progressTick) progressTick();
        std::vector<int> changedKeys;
        for (int key : keys)
        {
            if (!activeKey(key) || key == mKeyNumberOfA4) continue;
            if (!inBounds(key, pitches[static_cast<size_t>(key)] + delta)) return false;
            changedKeys.push_back(key);
        }
        if (changedKeys.empty()) return false;
        const double oldScore = score(entropy, curvature, anchor);
        const std::vector<double> oldPitches = pitches;
        for (int key : changedKeys) pitches[static_cast<size_t>(key)] += delta;
        rebuildAccumulatorFor(pitches, active);
        const double newEntropy = mSearch.accumulator.entropy();
        const double newCurvature = computeCurvaturePenalty(pitches, active);
        if (score(newEntropy, newCurvature, fullAnchor()) < oldScore - improvementThreshold)
        {
            entropy = newEntropy;
            curvature = newCurvature;
            anchor = fullAnchor();
            for (int key : changedKeys)
            {
                if (!fixed)
                {
                    mSearch.pitch[static_cast<size_t>(key)] = pitches[static_cast<size_t>(key)];
                    updateTuningcurve(key);
                }
            }
            return true;
        }
        pitches = oldPitches;
        rebuildAccumulatorFor(pitches, active);
        return false;
    };

    if (coordinatesOnly)
    {
        int noGain = 0;
        int sweeps = 0;
        while (!terminateThread() && std::chrono::steady_clock::now() < deadline
            && noGain < std::max(1, maxNoGainCycles) && (maxSweeps <= 0 || sweeps < maxSweeps))
        {
            const bool changed = optimizeCoordinates(windowCents, maxSweeps == 1);
            rebuildAccumulatorFor(pitches, active);
            entropy = mSearch.accumulator.entropy();
            curvature = computeCurvaturePenalty(pitches, active);
            noGain = changed ? 0 : noGain + 1;
            ++sweeps;
            if (progressTick) progressTick();
        }
        return !terminateThread() && std::chrono::steady_clock::now() < deadline;
    }

    int noGainCycles = 0;
    while (!terminateThread() && std::chrono::steady_clock::now() < deadline
           && noGainCycles < std::max(1, maxNoGainCycles))
    {
        bool changed = optimizeCoordinates(windowCents);
        if (terminateThread() || std::chrono::steady_clock::now() >= deadline) break;

        // Harmonic block neighborhood: octave, fifth, twelfth, and coupled triplet.
        const double maxBassWidth = mParameters && mParameters->hasDoubleParameter("maxBassWidth")
            ? mParameters->getDoubleParameter("maxBassWidth") : 50.0;
        const auto widths = AuditoryPreprocessing::computeMollifierWidths(mollifierScale, maxBassWidth);
        std::set<std::vector<int>> blocks;
        for (int key = 0; key < mNumberOfKeys; ++key)
        {
            const int offsets[] = {7, 12, 19};
            for (int offset : offsets)
                if (key + offset < mNumberOfKeys)
                    blocks.insert(std::vector<int>{key, key + offset});
            if (key + 19 < mNumberOfKeys)
                blocks.insert(std::vector<int>{key, key + 7, key + 12});
        }
        for (const auto& block : blocks)
        {
            if (terminateThread() || std::chrono::steady_clock::now() >= deadline) break;
            if (progressTick) progressTick();
            bool usable = true;
            for (int key : block) if (!activeKey(key) || key == mKeyNumberOfA4) usable = false;
            if (!usable) continue;
            double step = 0.5;
            if (!widths.empty())
            {
                const int key = block.front();
                const int bin = std::max(0, std::min(NumberOfBins - 1,
                    MathTools::roundToInteger(mFrozenSearchInputs ? mFrozenSearchInputs->equalTemperamentBins[static_cast<size_t>(key)] : ftom(mPiano.getEqualTempFrequency(key, 0.0, 440.0)))));
                step = std::max(0.1, 0.5 * widths[static_cast<size_t>(bin)]);
            }
            step = std::round(step * 10.0) / 10.0;
            const auto saved = pitches;
            const double savedEntropy = entropy;
            const double savedCurvature = curvature;
            double bestScore = score(entropy, curvature, anchor);
            std::vector<double> bestPitches = pitches;
            for (int key : block)
            {
                int shift = 0;
                const auto& spectrum = mSearch.bank.spectrumForPitch(
                    key, saved[static_cast<size_t>(key)], mRecordedPitches[static_cast<size_t>(key)], shift);
                mSearch.accumulator.remove(spectrum, shift);
            }
            bool enumerationAborted = false;
            std::function<void(size_t)> enumerate = [&](size_t position)
            {
                if (progressTick) progressTick();
                if (enumerationAborted) return;
                if (terminateThread() || std::chrono::steady_clock::now() >= deadline)
                {
                    enumerationAborted = true;
                    return;
                }
                if (position == block.size())
                {
                    const double h = mSearch.accumulator.entropy();
                    const double r = computeCurvaturePenalty(pitches, active);
                    const double j = score(h, r, fullAnchor());
                    if (j < bestScore - improvementThreshold) { bestScore = j; bestPitches = pitches; }
                    return;
                }
                const int key = block[position];
                const size_t index = static_cast<size_t>(key);
                const double origin = saved[index];
                for (int mult = -1; mult <= 1; ++mult)
                {
                    const double value = origin + mult * step;
                    if (!inBounds(key, value)) continue;
                    pitches[index] = value;
                    int shift = 0;
                    const auto& spectrum = mSearch.bank.spectrumForPitch(
                        key, value, mRecordedPitches[index], shift);
                    mSearch.accumulator.add(spectrum, shift);
                    enumerate(position + 1);
                    mSearch.accumulator.remove(spectrum, shift);
                    if (enumerationAborted) break;
                }
                pitches[index] = origin;
            };
            enumerate(0);
            for (int key : block)
            {
                int shift = 0;
                const auto& spectrum = mSearch.bank.spectrumForPitch(
                    key, saved[static_cast<size_t>(key)], mRecordedPitches[static_cast<size_t>(key)], shift);
                mSearch.accumulator.add(spectrum, shift);
            }
            if (enumerationAborted)
            {
                pitches = saved;
                entropy = savedEntropy;
                curvature = savedCurvature;
                break;
            }
            if (bestPitches != saved)
            {
                pitches = bestPitches;
                anchor = fullAnchor();
                rebuildAccumulatorFor(pitches, active);
                entropy = mSearch.accumulator.entropy();
                curvature = computeCurvaturePenalty(pitches, active);
                for (int key : block)
                {
                    if (pitches[static_cast<size_t>(key)] == saved[static_cast<size_t>(key)]) continue;
                    if (!fixed)
                    {
                        mSearch.pitch[static_cast<size_t>(key)] = pitches[static_cast<size_t>(key)];
                        updateTuningcurve(key);
                    }
                }
                changed = true;
            }
            else
            {
                pitches = saved;
                entropy = savedEntropy;
                curvature = savedCurvature;
            }
        }

        // Deterministic section translations and fixed larger perturbations.
        const double perturbations[] = {5.0, -5.0, 2.0, -2.0, 1.0, -1.0};
        for (int boundary = 0; boundary < mNumberOfKeys; ++boundary)
        {
            if (terminateThread() || std::chrono::steady_clock::now() >= deadline) break;
            if (progressTick) progressTick();
            for (double delta : perturbations)
            {
                std::vector<int> left;
                std::vector<int> right;
                for (int key = 0; key <= boundary; ++key) left.push_back(key);
                for (int key = boundary; key < mNumberOfKeys; ++key) right.push_back(key);
                changed = trySectionMove(left, delta) || changed;
                changed = trySectionMove(right, delta) || changed;
            }
        }

        const bool coordinateChanged = optimizeCoordinates(windowCents);
        changed = coordinateChanged || changed;

        const std::vector<double> previousBins = mSearch.accumulator.values();
        const double previousT = mSearch.accumulator.weightedLogSum();
        rebuildAccumulatorFor(pitches, active);
        double maxBinError = 0.0;
        const auto& rebuiltBins = mSearch.accumulator.values();
        for (size_t bin = 0; bin < previousBins.size(); ++bin)
            maxBinError = std::max(maxBinError, std::abs(previousBins[bin] - rebuiltBins[bin]));
        const double absoluteTError = std::abs(previousT - mSearch.accumulator.weightedLogSum());
        const bool relativeTAvailable = std::abs(previousT) > 1e-12;
        const double relativeTError = relativeTAvailable
            ? absoluteTError / std::abs(previousT) : 0.0;
        if (maxBinError > 1e-9 || (relativeTAvailable
            ? relativeTError > 1e-9 : absoluteTError > 1e-9))
        {
            if (relativeTAvailable)
            {
                LogW("Deterministic accumulator drift exceeds 1e-9: bins=%.3e, dT=%.3e, relT=%.3e",
                    maxBinError, absoluteTError, relativeTError);
            }
            else
            {
                LogW("Deterministic accumulator drift exceeds 1e-9: bins=%.3e, dT_abs=%.3e, relT unavailable",
                    maxBinError, absoluteTError);
            }
        }
        entropy = mSearch.accumulator.entropy();
        curvature = computeCurvaturePenalty(pitches, active);
        noGainCycles = changed ? 0 : noGainCycles + 1;
        if (progressTick) progressTick();
    }
    return !terminateThread() && std::chrono::steady_clock::now() < deadline;
}

bool EntropyMinimizer::computeLeastSquaresCandidate(CandidateResult& candidate,
    std::chrono::steady_clock::time_point deadline)
{
    const int n = mNumberOfKeys;
    const int a4 = mKeyNumberOfA4;
    if (n <= 0 || a4 < 0 || a4 >= n ||
        mCommunSpectraCalculate.size() != static_cast<size_t>(n)) return false;
    const auto stopped = [&]() { return terminateThread() || std::chrono::steady_clock::now() >= deadline; };
    const double muSmooth = 0.015, muAnchor = 1e-4;
    const double anchor = 1200.0 * std::log2(mPiano.getConcertPitch() / 440.0);
    if (!std::isfinite(anchor)) return false;
    std::vector<double> b(n), base(n), low(n), high(n), p(n);
    std::vector<std::vector<double>> matrix(n, std::vector<double>(n, 0.0));
    std::vector<double> rhs(n, 0.0);
    // Frozen partial energies at C13, using the normalized common spectrum
    // before mollification. The SPLA values are linear intensity weights.
    std::vector<std::array<double, 11>> energy(n), frequency(n);
    for (int k = 0; k < n; ++k)
    {
        if (stopped()) return false;
        const size_t j = static_cast<size_t>(k);
        // The preprocessing policy has already applied its effective B to
        // the keys. mBForCurve is a separate smoothed initial-curve estimate.
        b[j] = mKeys[k].getMeasuredInharmonicity();
        if (!std::isfinite(b[j]) || b[j] <= 1e-6) b[j] = 0.0;
        base[j] = mInitialPitch[j];
        low[j] = base[j] - getTolerance(k);
        high[j] = base[j] + getTolerance(k);
        p[j] = base[j];
        const auto& spectrum = mCommunSpectraCalculate[j];
        if (spectrum.size() != static_cast<size_t>(Key::NumberOfBins)) return false;
        const double f0 = mPiano.getEqualTempFrequency(k, base[j], 440.0);
        for (int h = 1; h <= 10; ++h)
        {
            const double f = h * f0 * std::sqrt((1.0 + h*h*b[j]) / (1.0 + b[j]));
            frequency[j][h] = f;
            double e = 0.0;
            if (std::isfinite(f) && f > 0.0)
            {
                const double index = Key::FrequencyToRealIndex(f);
                if (std::isfinite(index) && index >= -0.5 && index < Key::NumberOfBins - 0.5)
                {
                    const int m = static_cast<int>(std::round(index));
                    for (int t = std::max(0, m-20); t <= std::min(Key::NumberOfBins-1, m+20); ++t)
                        e += spectrum[static_cast<size_t>(t)];
                }
            }
            energy[j][h] = e >= 1e-7 ? e : 0.0;
        }
    }
    if (anchor < low[a4] - 1e-8 || anchor > high[a4] + 1e-8)
    {
        LogW("C5-LS: concert pitch outside C13 tolerance at A4; candidate skipped.");
        return false;
    }
    low[a4] = high[a4] = p[a4] = anchor;
    auto addTerm = [&](const std::vector<std::pair<int, double>>& coefficients,
                       double target, double weight)
    {
        if (!(weight > 0.0)) return;
        for (const auto& x : coefficients)
        {
            rhs[x.first] += weight * x.second * target;
            for (const auto& y : coefficients)
                matrix[x.first][y.first] += weight * x.second * y.second;
        }
    };
    auto reliability = [&](int k)
    {
        if (!mKeys[k].isRecorded() || b[k] <= 1e-6) return 0.0;
        return mKeys[k].getRecognitionQuality() == 0.0 ? 0.35 : 1.0;
    };
    auto pairWeight = [&](int lo, int hl, int hi, int hh)
    {
        if (energy[lo][hl] <= 0.0 || energy[hi][hh] <= 0.0) return 0.0;
        const double f = std::max(frequency[lo][hl], frequency[hi][hh]);
        const double hf = std::max(0.0, std::min(1.0, (11000.0-f)/4500.0));
        return reliability(lo) * reliability(hi) * hf;
    };
    auto delta = [&](int k, int h)
    { return 600.0 / std::log(2.0) * std::log((1.0+h*h*b[k])/(1.0+b[k])); };
    auto observation = [&](int lo, int hl, int hi, int hh, double weight)
    {
        // Target is the equal-tempered interval, so epsilon_ET cancels.
        addTerm({{lo, -1.0}, {hi, 1.0}}, delta(lo, hl)-delta(hi, hh), weight);
    };
    for (int k = 0; k < n; ++k)
    {
        if (k+12 < n)
        {
            const bool lowRegister = k-a4 >= -48 && k-a4 <= -37;
            const int count = lowRegister ? 5 : 3;
            const int loPartials[] = {2, 4, 6, 8, 10};
            const int hiPartials[] = {1, 2, 3, 4, 5};
            double total = 0.0, energies[5] = {};
            for (int i = 0; i < count; ++i)
                total += energies[i] = std::min(energy[k][loPartials[i]], energy[k+12][hiPartials[i]]);
            if (total > 0.0)
                for (int i = 0; i < count; ++i)
                    observation(k, loPartials[i], k+12, hiPartials[i],
                        energies[i]/total * pairWeight(k, loPartials[i], k+12, hiPartials[i]));
        }
        if (k+7 < n) observation(k, 3, k+7, 2, 0.35 * pairWeight(k, 3, k+7, 2));
        if (k+5 < n) observation(k, 4, k+5, 3, 0.28 * pairWeight(k, 4, k+5, 3));
        addTerm({{k, 1.0}}, base[k], muAnchor);
    }
    int breakKey = mPiano.getKeyboard().getNumberOfBassKeys();
    if (mParameters && mParameters->hasIntParameter("breakKeyIndex") &&
        mParameters->getIntParameter("breakKeyIndex") > 0)
        breakKey = mParameters->getIntParameter("breakKeyIndex");
    breakKey = std::max(1, std::min(n-1, breakKey));
    const auto transitions = curvatureTransitions(breakKey);
    for (int k = 1; k+1 < n; ++k)
        addTerm({{k-1, 1.0}, {k, -2.0}, {k+1, 1.0}}, 0.0,
            muSmooth * transitions.weight(k));
    // Projected Gauss-Seidel on the continuous box.
    bool converged = false;
    for (int iteration = 0; iteration < 10000 && !stopped(); ++iteration)
    {
        double change = 0.0;
        for (int k = 0; k < n; ++k)
        {
            if (k == a4) continue;
            double v = rhs[k];
            for (int j = 0; j < n; ++j) if (j != k) v -= matrix[k][j] * p[j];
            v = std::max(low[k], std::min(high[k], v / matrix[k][k]));
            change = std::max(change, std::abs(v-p[k]));
            p[k] = v;
        }
        if (change < 1e-10) { converged = true; break; }
    }
    if (!converged) return false;
    for (int k = 0; k < n; ++k)
    {
        if (k == a4) continue;
        const double lo = std::ceil(low[k]*10.0-1e-8)/10.0;
        const double hi = std::floor(high[k]*10.0+1e-8)/10.0;
        if (lo > hi) return false;
        p[k] = std::max(lo, std::min(hi, std::round(p[k]*10.0)/10.0));
    }
    candidate.id = "C5-LS";
    candidate.pitches = std::move(p);
    return true;
}

bool EntropyMinimizer::generateCandidateSeeds(std::vector<CandidateResult>& candidates,
    std::chrono::steady_clock::time_point deadline,
    const std::function<void()>& progressTick)
{
    if (mNumberOfKeys <= 0 || mKeyNumberOfA4 < 0 || mKeyNumberOfA4 >= mNumberOfKeys)
        return false;
    LogI("Building candidate seeds");
    const TraditionalCandidateConfig config;
    const double gridScale = 1.0 / config.gridCents;
    const auto snap = [&config](double value)
    { return std::round(value / config.gridCents) * config.gridCents; };
    const auto B = [this](int key)
    {
        if (mBForCurve.size() == static_cast<size_t>(mNumberOfKeys))
            return std::max(0.0, mBForCurve[static_cast<size_t>(key)]);
        return std::max(0.0, mKeys[key].getMeasuredInharmonicity());
    };
    auto bps = [this, &B](int lowKey, int lowPartial, int highKey, int highPartial,
                          const std::vector<double>& pitch)
    {
        const double lowF0 = mPiano.getEqualTempFrequency(lowKey, pitch[static_cast<size_t>(lowKey)], 440.0);
        const double highF0 = mPiano.getEqualTempFrequency(highKey, pitch[static_cast<size_t>(highKey)], 440.0);
        const double low = lowPartial * lowF0 * std::sqrt(1.0 + B(lowKey) * lowPartial * lowPartial);
        const double high = highPartial * highF0 * std::sqrt(1.0 + B(highKey) * highPartial * highPartial);
        return high - low;
    };
    auto solve = [&](std::vector<double>& pitch, int key, int lowKey, int lowPartial,
                     int highKey, int highPartial, double target)
    {
        if (key < 0 || key >= mNumberOfKeys || lowKey < 0 || lowKey >= mNumberOfKeys
            || highKey < 0 || highKey >= mNumberOfKeys) return false;
        const double low = std::ceil((mInitialPitch[static_cast<size_t>(key)] - getTolerance(key)) * gridScale - 1e-8) / gridScale;
        const double high = std::floor((mInitialPitch[static_cast<size_t>(key)] + getTolerance(key)) * gridScale + 1e-8) / gridScale;
        bool found = false;
        double bestPitch = pitch[static_cast<size_t>(key)];
        double bestCost = std::numeric_limits<double>::infinity();
        for (long long grid = static_cast<long long>(std::ceil(low * gridScale - 1e-8));
             grid <= static_cast<long long>(std::floor(high * gridScale + 1e-8)); ++grid)
        {
            if (terminateThread() || std::chrono::steady_clock::now() >= deadline) return false;
            const double value = config.gridCents * static_cast<double>(grid);
            pitch[static_cast<size_t>(key)] = value;
            const double error = bps(lowKey, lowPartial, highKey, highPartial, pitch) - target;
            const double cost = error * error;
            if (!found || cost < bestCost - config.tieToleranceBpsSquared
                || (std::abs(cost - bestCost) <= config.tieToleranceBpsSquared && value < bestPitch))
            {
                found = true;
                bestCost = cost;
                bestPitch = value;
            }
        }
        if (found) pitch[static_cast<size_t>(key)] = bestPitch;
        return found;
    };
    const auto initialCurve = [this, &snap]()
    {
        std::vector<double> curve(static_cast<size_t>(mNumberOfKeys));
        for (int k = 0; k < mNumberOfKeys; ++k) curve[static_cast<size_t>(k)] = snap(mInitialPitch[static_cast<size_t>(k)]);
        if (mKeyNumberOfA4 >= 0 && mKeyNumberOfA4 < mNumberOfKeys) curve[static_cast<size_t>(mKeyNumberOfA4)] = 0.0;
        return curve;
    };

    CandidateResult c0;
    c0.id = "C0";
    c0.pitches = initialCurve();
    candidates.push_back(c0);
    if (progressTick) progressTick();

    const int a4 = mKeyNumberOfA4;
    const int f3 = a4 - 16;
    const int f4 = a4 - 4;
    if (a4 <= 13 || mNumberOfKeys - a4 <= 13)
    {
        candidates.front().id = "C0-short-keyboard-fallback";
        for (int k = 0; k < mNumberOfKeys; ++k)
            candidates.front().pitches[static_cast<size_t>(k)] = snap(getRecordedPitchET440(k));
        candidates.front().pitches[static_cast<size_t>(a4)] = 0.0;
        LogW("C13 is unavailable for this keyboard span; using recorded pitches as the C0 fallback and skipping C1-C3.");
        return true;
    }
    if (f3 < 0 || f4 >= mNumberOfKeys || a4 - 12 < 0 || a4 + 1 >= mNumberOfKeys)
        return true; // C0 remains usable on reduced keyboards.

    struct Beat { int lo; int nlo; int hi; int nhi; double target; };
    struct Inequality { Beat left; Beat right; };
    const auto c1ConstructionStart = std::chrono::steady_clock::now();
    LogD("Building C1 three-thirds partition");
    CandidateResult c1;
    c1.id = "C1";
    c1.pitches = initialCurve();
    const int a3 = a4 - 12, csharp4 = a4 - 8;
    c1.constructionOrder = {a4, a3, f3, csharp4, f4, a4-13, a4-9, a4-5,
        a4-14, a4-10, a4-6, a4-15, a4-11, a4-7};
    if (!solve(c1.pitches, a3, a3, 2, a4, 1, config.c1OctaveTarget)
        || !solve(c1.pitches, f3, f3, 5, a3, 4, config.c1F3Target)
        || !solve(c1.pitches, csharp4, a3, 5, csharp4, 4, config.c1CSharp4Target)
        || !solve(c1.pitches, f4, csharp4, 5, f4, 4, config.c1F4Target))
        LogW("C1: one or more pillar targets could not be placed within tolerance");
    if (terminateThread() || std::chrono::steady_clock::now() >= deadline) return false;

    const std::vector<Beat> targets = {
        {f3, 3, a4 - 9, 2, config.c1FifthTarget}, {a3, 3, a4 - 5, 2, config.c1FifthTarget},
        {a4 - 13, 3, a4 - 6, 2, config.c1FifthTarget}, {a4 - 15, 3, csharp4, 2, config.c1FifthTarget},
        {a4 - 7, 3, a4, 2, config.c1FifthTarget},
        {a4 - 13, 4, csharp4, 3, config.c1FourthTarget}, {a4 - 14, 4, a4 - 9, 3, config.c1FourthTarget},
        {a4 - 10, 4, a4 - 5, 3, config.c1FourthTarget}, {a4 - 11, 4, a4 - 6, 3, config.c1FourthTarget},
        {a3, 4, a4 - 7, 3, config.c1FourthTarget}
    };
    const std::vector<Inequality> inequalities = {
        {{a3,5,csharp4,4,0},{a4-13,5,f4,3,0}},
        {{a4-13,5,f4,3,0},{csharp4,5,f4,4,0}},
        {{a4-13,5,a4-9,4,0},{a3,5,csharp4,4,0}},
        {{a4-9,5,a4-5,4,0},{csharp4,5,f4,4,0}},
        {{a4-14,5,a4-5,3,0},{a4-13,5,f4,3,0}},
        {{a4-14,5,a4-10,4,0},{a4-13,5,a4-9,4,0}},
        {{a4-10,5,a4-6,4,0},{a4-9,5,a4-5,4,0}},
        {{a4-15,5,a4-6,3,0},{a4-14,5,a4-5,3,0}},
        {{a4-15,5,a4-11,4,0},{a4-14,5,a4-10,4,0}},
        {{a4-11,5,a4-7,4,0},{a4-10,5,a4-6,4,0}}
    };
    auto c1Cost = [&](const std::vector<double>& pitch)
    {
        double cost = 0.0;
        for (const auto& target : targets)
        {
            const double error = bps(target.lo, target.nlo, target.hi, target.nhi, pitch) - target.target;
            cost += error * error;
        }
        for (const auto& inequality : inequalities)
        {
            const double left = bps(inequality.left.lo, inequality.left.nlo,
                inequality.left.hi, inequality.left.nhi, pitch);
            const double right = bps(inequality.right.lo, inequality.right.nlo,
                inequality.right.hi, inequality.right.nhi, pitch);
            const double violation = std::max(0.0, left - right + config.c1ProgressionMargin);
            cost += config.c1ProgressionPenalty * violation * violation;
        }
        return cost;
    };
    const int c1Notes[] = {a4-13,a4-9,a4-5,a4-14,a4-10,a4-6,a4-15,a4-11,a4-7};
    for (int cycle = 0; cycle < 1000; ++cycle)
    {
        if (terminateThread()) return false;
        bool changed = false;
        for (int key : c1Notes)
        {
            if (std::chrono::steady_clock::now() >= deadline) return false;
            if (key < 0 || key >= mNumberOfKeys) continue;
            const double old = c1.pitches[static_cast<size_t>(key)];
            const double lower = mInitialPitch[static_cast<size_t>(key)] - getTolerance(key);
            const double upper = mInitialPitch[static_cast<size_t>(key)] + getTolerance(key);
            double best = old;
            double bestCost = c1Cost(c1.pitches);
            for (long long grid = static_cast<long long>(std::ceil(lower * gridScale - 1e-8));
                 grid <= static_cast<long long>(std::floor(upper * gridScale + 1e-8)); ++grid)
            {
                const double value = config.gridCents * static_cast<double>(grid);
                c1.pitches[static_cast<size_t>(key)] = value;
                const double cost = c1Cost(c1.pitches);
                if (cost < bestCost - config.tieToleranceBpsSquared
                    || (std::abs(cost - bestCost) <= config.tieToleranceBpsSquared && value < best))
                { best = value; bestCost = cost; }
            }
            c1.pitches[static_cast<size_t>(key)] = best;
            changed = changed || best != old;
        }
        if (!changed) break;
    }
    c1.constructionSeconds = std::chrono::duration<double>(
        std::chrono::steady_clock::now() - c1ConstructionStart).count();
    LogD("C1 partition built in %.2f s", c1.constructionSeconds);

    const auto c2ConstructionStart = std::chrono::steady_clock::now();
    LogD("Building C2 fifths-and-fourths partition");
    CandidateResult c2;
    c2.id = "C2";
    c2.pitches = initialCurve();
    c2.constructionOrder = {a4, a4-7, a4+config.c2PivotOffset, a4-9, a4-4, a4-11, a4-6,
        a4-13, a4-8, a4-15, a4-10, a4-5, a4-14, a3, f3};
    const int g4 = a4 + config.c2PivotOffset;
    if (g4 >= 0 && g4 < mNumberOfKeys)
    {
        solve(c2.pitches, a4-7, a4-7, 3, a4, 2, config.c2FifthTarget);
        solve(c2.pitches, g4, a4-7, 4, g4, 3, config.c2FourthTarget);
        if (terminateThread() || std::chrono::steady_clock::now() >= deadline) return false;
        const struct { int key; int anchor; int nlo; int nhi; double target; bool keyIsLow; } c2chain[] = {
            {a4-9,g4,3,2,config.c2FifthTarget,true}, {a4-4,a4-9,4,3,config.c2FourthTarget,false},
            {a4-11,a4-4,3,2,config.c2FifthTarget,true}, {a4-6,a4-11,4,3,config.c2FourthTarget,false},
            {a4-13,a4-6,3,2,config.c2FifthTarget,true}, {a4-8,a4-13,4,3,config.c2FourthTarget,false},
            {a4-15,a4-8,3,2,config.c2FifthTarget,true}, {a4-10,a4-15,4,3,config.c2FourthTarget,false},
            {a4-5,a4-10,4,3,config.c2FourthTarget,false}, {a4-14,a4-9,4,3,config.c2FourthTarget,true},
            {a4-12,a4-5,3,2,config.c2FifthTarget,true}, {a4-16,a4-9,3,2,config.c2FifthTarget,true}
        };
        for (const auto& item : c2chain)
        {
            if (item.keyIsLow) solve(c2.pitches, item.key, item.key, item.nlo, item.anchor, item.nhi, item.target);
            else solve(c2.pitches, item.key, item.anchor, item.nlo, item.key, item.nhi, item.target);
            if (terminateThread() || std::chrono::steady_clock::now() >= deadline) return false;
        }
    }
    c2.constructionSeconds = std::chrono::duration<double>(
        std::chrono::steady_clock::now() - c2ConstructionStart).count();
    LogD("C2 partition built in %.2f s", c2.constructionSeconds);

    const auto c3ConstructionStart = std::chrono::steady_clock::now();
    LogD("Building C3 Fa-to-Fa partition");
    CandidateResult c3;
    c3.id = "C3";
    c3.pitches = initialCurve();
    c3.constructionOrder = {a4, f3, f4, a4-9, a4-14, a4-7, a3, a4-5,
        a4-10, a4-15, a4-8, a4-13, a4-6, a4-11};
    solve(c3.pitches, a4-16, a4-16, 5, a4, 2, config.c1F3Target);
    solve(c3.pitches, a4-4, a4-16, 2, a4-4, 1, config.c1OctaveTarget);
    if (terminateThread() || std::chrono::steady_clock::now() >= deadline) return false;
    const struct { int key; int anchor; bool keyIsLow; bool fifth; } c3chain[] = {
        {a4-9,a4-16,false,true}, {a4-14,a4-9,true,false},
        {a4-7,a4-14,false,true}, {a4-12,a4-7,true,false},
        {a4-5,a4-12,false,true}, {a4-10,a4-5,true,false},
        {a4-15,a4-10,true,false}, {a4-8,a4-15,false,true},
        {a4-13,a4-8,true,false}, {a4-6,a4-13,false,true},
        {a4-11,a4-6,true,false}
    };
    for (const auto& item : c3chain)
    {
        const int lowKey = item.keyIsLow ? item.key : item.anchor;
        const int highKey = item.keyIsLow ? item.anchor : item.key;
        const int lowPartial = item.fifth ? 3 : 4;
        const int highPartial = item.fifth ? 2 : 3;
        solve(c3.pitches, item.key, lowKey, lowPartial, highKey, highPartial,
            item.fifth ? config.c3FifthTarget : config.c3FourthTarget);
        if (terminateThread() || std::chrono::steady_clock::now() >= deadline) return false;
    }
    c3.constructionSeconds = std::chrono::duration<double>(
        std::chrono::steady_clock::now() - c3ConstructionStart).count();
    LogD("C3 partition built in %.2f s", c3.constructionSeconds);

    auto activeMaskFor = [&](const CandidateResult& candidate)
    {
        std::vector<unsigned char> active(static_cast<size_t>(mNumberOfKeys), 0);
        for (int key : candidate.constructionOrder)
            if (key >= 0 && key < mNumberOfKeys) active[static_cast<size_t>(key)] = 1;
        active[static_cast<size_t>(a4)] = 1;
        return active;
    };
    auto distanceToRangeSquared = [](double value, double minimum, double maximum)
    {
        if (value < minimum) return (minimum - value) * (minimum - value);
        if (value > maximum) return (value - maximum) * (value - maximum);
        return 0.0;
    };
    auto isActive = [](const std::vector<unsigned char>& active, int key)
    { return active[static_cast<size_t>(key)] != 0; };
    auto placeTrebleKey = [&](CandidateResult& candidate, int key)
    {
        auto active = activeMaskFor(candidate);
        if (key < 0 || key >= mNumberOfKeys) return false;
        if (key == a4 || key <= f4) return true;
        if (key - 12 < 0) return false;
        if (isActive(active, key)) return true;
        if (terminateThread() || std::chrono::steady_clock::now() >= deadline) return false;
        auto cost = [&](double value)
        {
            candidate.pitches[static_cast<size_t>(key)] = value;
            const double octave21 = bps(key-12, 2, key, 1, candidate.pitches);
            const double octave42 = bps(key-12, 4, key, 2, candidate.pitches);
            const double target21 = key <= a4+config.trebleOctaveMidMaximumOffset
                ? config.trebleOctaveMidTarget : config.trebleOctaveHighTarget;
            double result = (octave21-target21)*(octave21-target21)
                + (key <= a4+config.trebleOctave42MaximumOffset
                    ? (octave42-config.trebleOctave42Target)*(octave42-config.trebleOctave42Target) : 0.0);
            if (octave21 < config.trebleOctaveMinimum) return std::numeric_limits<double>::infinity();
            if (key >= a4+config.extensionIntervalMinimumOffset
                && key <= a4+config.extensionIntervalMaximumOffset)
            {
                if (key-7 >= 0)
                    result += config.extensionIntervalRangePenaltyWeight
                        * distanceToRangeSquared(bps(key-7, 3, key, 2, candidate.pitches),
                            config.fifthRangeMinimum, config.fifthRangeMaximum);
                if (key-5 >= 0)
                    result += config.extensionIntervalRangePenaltyWeight
                        * distanceToRangeSquared(bps(key-5, 4, key, 3, candidate.pitches),
                            config.fourthRangeMinimum, config.fourthRangeMaximum);
            }
            if (key <= a4+config.sixthProgressionMaximumOffset && key-10 >= 0)
            {
                const double currentSixth = bps(key-9, 5, key, 3, candidate.pitches);
                const double previousSixth = bps(key-10, 5, key-1, 3, candidate.pitches);
                const double deficit = std::max(0.0,
                    previousSixth + config.sixthProgressionMinimum - currentSixth);
                result += config.sixthProgressionPenaltyWeight * deficit * deficit;
            }
            return result;
        };
        double best = candidate.pitches[static_cast<size_t>(key)];
        double bestCost = std::numeric_limits<double>::infinity();
        for (long long g = static_cast<long long>(std::ceil((mInitialPitch[static_cast<size_t>(key)]-getTolerance(key))*gridScale));
             g <= static_cast<long long>(std::floor((mInitialPitch[static_cast<size_t>(key)]+getTolerance(key))*gridScale)); ++g)
        {
            if (terminateThread() || std::chrono::steady_clock::now() >= deadline) return false;
            const double value = config.gridCents * g;
            const double valueCost = cost(value);
            if (std::isfinite(valueCost) && (valueCost < bestCost - config.tieToleranceBpsSquared
                || (std::abs(valueCost-bestCost)<=config.tieToleranceBpsSquared && value<best)))
            { best = value; bestCost = valueCost; }
        }
        if (!std::isfinite(bestCost))
            LogW("No treble octave placement satisfies the hard 2:1 floor for key %d; retaining its C13 value", key);
        candidate.pitches[static_cast<size_t>(key)] = best;
        candidate.constructionOrder.push_back(key);
        return true;
    };
    auto placeBassKey = [&](CandidateResult& candidate, int key)
    {
        auto active = activeMaskFor(candidate);
        if (key < 0 || key >= mNumberOfKeys || key + 12 >= mNumberOfKeys) return false;
        if (isActive(active, key)) return true;
        if (terminateThread() || std::chrono::steady_clock::now() >= deadline) return false;
        auto cost = [&](double value)
        {
            candidate.pitches[static_cast<size_t>(key)] = value;
            const double octave21 = bps(key, 2, key+12, 1, candidate.pitches);
            const double octave42 = bps(key, 4, key+12, 2, candidate.pitches);
            const double octave63 = bps(key, 6, key+12, 3, candidate.pitches);
            const double e21 = octave21 - config.bassOctave21Target;
            const double e42 = octave42 - config.bassOctave42Target;
            const double e63 = octave63 - config.bassOctave63Target;
            if (octave21 < config.bassOctave21Minimum) return std::numeric_limits<double>::infinity();
            double result = e21*e21 + e42*e42
                + (key < a4+config.bassOctave63WeightOffset
                    ? config.bassOctave63WeightBelowA4Minus30 : 1.0)*e63*e63;
            const int fifthHighKey = key + 7;
            const int fourthHighKey = key + 5;
            if (fifthHighKey >= a4+config.extensionIntervalMinimumOffset
                && fifthHighKey <= a4+config.extensionIntervalMaximumOffset)
                result += config.extensionIntervalRangePenaltyWeight
                    * distanceToRangeSquared(bps(key, 3, fifthHighKey, 2, candidate.pitches),
                        config.fifthRangeMinimum, config.fifthRangeMaximum);
            if (fourthHighKey >= a4+config.extensionIntervalMinimumOffset
                && fourthHighKey <= a4+config.extensionIntervalMaximumOffset)
                result += config.extensionIntervalRangePenaltyWeight
                    * distanceToRangeSquared(bps(key, 4, fourthHighKey, 3, candidate.pitches),
                        config.fourthRangeMinimum, config.fourthRangeMaximum);
            return result;
        };
        double best = candidate.pitches[static_cast<size_t>(key)];
        double bestCost = std::numeric_limits<double>::infinity();
        for (long long g = static_cast<long long>(std::ceil((mInitialPitch[static_cast<size_t>(key)]-getTolerance(key))*gridScale));
             g <= static_cast<long long>(std::floor((mInitialPitch[static_cast<size_t>(key)]+getTolerance(key))*gridScale)); ++g)
        {
            if (terminateThread() || std::chrono::steady_clock::now() >= deadline) return false;
            const double value = config.gridCents * g;
            const double valueCost = cost(value);
            if (std::isfinite(valueCost) && (valueCost < bestCost - config.tieToleranceBpsSquared
                || (std::abs(valueCost-bestCost)<=config.tieToleranceBpsSquared && value<best)))
            { best = value; bestCost = valueCost; }
        }
        if (!std::isfinite(bestCost))
            LogW("No bass octave placement satisfies the hard 2:1 floor for key %d; retaining its C13 value", key);
        candidate.pitches[static_cast<size_t>(key)] = best;
        candidate.constructionOrder.push_back(key);
        return true;
    };
    auto extendCompletely = [&](CandidateResult& candidate)
    {
        for (int key = a4 - 3; key < mNumberOfKeys; ++key)
            if (!placeTrebleKey(candidate, key)) return false;
        for (int key = a4 - 17; key >= 0; --key)
            if (!placeBassKey(candidate, key)) return false;
        return true;
    };
    auto appendFamilyCandidate = [&](const CandidateResult& partition, const std::string& family)
    {
        const auto stageStart = std::chrono::steady_clock::now();
        CandidateResult candidate = partition;
        candidate.id = family;
        LogD("Candidate %s acoustic octave extension started", family.c_str());
        if (!extendCompletely(candidate)) return false;
        candidate.constructionSeconds += std::chrono::duration<double>(
            std::chrono::steady_clock::now() - stageStart).count();
        LogD("Candidate %s acoustic seed built in %.2f s",
            family.c_str(), candidate.constructionSeconds);
        candidates.push_back(std::move(candidate));
        if (progressTick) progressTick();
        return true;
    };

    auto appendPitchClassCandidate = [&](const CandidateResult& partition, const std::string& family,
        const std::vector<std::pair<const char*, int>>& pitchClasses)
    {
        const auto candidateStart = std::chrono::steady_clock::now();
        CandidateResult candidate = partition;
        candidate.id = family;

        std::vector<unsigned char> placed(static_cast<size_t>(mNumberOfKeys), 0);
        for (int key : partition.constructionOrder)
        {
            if (key >= 0 && key < mNumberOfKeys)
                placed[static_cast<size_t>(key)] = 1;
        }
        placed[static_cast<size_t>(a4)] = 1;

        // La construction par classes minimise le même type d'objectif que
        // V2, sur les notes actives à cette étape.
        constexpr double constructionLambda = 2e-5;
        const double anchorWeight = bassAnchorWeight();
        const int anchorEnd = bassAnchorEnd();
        int breakKey = mPiano.getKeyboard().getNumberOfBassKeys();
        if (mParameters && mParameters->hasIntParameter("breakKeyIndex")
            && mParameters->getIntParameter("breakKeyIndex") > 0)
            breakKey = mParameters->getIntParameter("breakKeyIndex");
        breakKey = std::clamp(breakKey, 1, mNumberOfKeys - 1);
        const auto transitions = curvatureTransitions(breakKey);

        LogD("Candidate %s cumulative pitch-class construction started; fixed partition keys=%zu",
            family.c_str(), static_cast<size_t>(std::count(placed.begin(), placed.end(), 1)));
        for (const auto& pitchClass : pitchClasses)
        {
            if (terminateThread() || std::chrono::steady_clock::now() >= deadline) return false;

            std::vector<int> keys;
            for (int key = 0; key < mNumberOfKeys; ++key)
            {
                int remainder = (key - a4 - pitchClass.second) % 12;
                if (remainder < 0) remainder += 12;
                if (remainder == 0 && !placed[static_cast<size_t>(key)])
                    keys.push_back(key);
            }
            if (keys.empty()) continue;

            std::vector<unsigned char> active = placed;
            for (int key : keys) active[static_cast<size_t>(key)] = 1;
            rebuildAccumulatorFor(candidate.pitches, active);

            CandidateResult::ConstructionStage stage;
            stage.id = std::string("pc-") + pitchClass.first;
            stage.activeKeyCount = static_cast<int>(std::count(active.begin(), active.end(), 1));
            stage.entropyBefore = mSearch.accumulator.entropy();
            stage.curvatureBefore = computeCurvaturePenalty(candidate.pitches, active);
            const auto stageStart = std::chrono::steady_clock::now();

            // Seule la classe courante bouge. Les notes encore absentes sont
            // exclues de H, de R et du rappel.
            auto localCurvature = [&](int key, double value)
            {
                double sum = 0.0;
                auto at = [&](int k) { return k == key ? value : candidate.pitches[static_cast<size_t>(k)]; };
                for (int center = std::max(1, key - 1); center <= std::min(mNumberOfKeys - 2, key + 1); ++center)
                {
                    if (!active[center - 1] || !active[center] || !active[center + 1]) continue;
                    const double d = at(center + 1) - 2.0 * at(center) + at(center - 1);
                    sum += transitions.weight(center) * d * d;
                }
                return sum;
            };
            for (;;)
            {
                if (terminateThread() || std::chrono::steady_clock::now() >= deadline) return false;
                bool changed = false;
                for (int key : keys)
                {
                    if (terminateThread() || std::chrono::steady_clock::now() >= deadline) return false;
                    const size_t index = static_cast<size_t>(key);
                    const double oldPitch = candidate.pitches[index];
                    const double oldEntropy = mSearch.accumulator.entropy();
                    const double oldLocalR = localCurvature(key, oldPitch);
                    const double oldAnchorDelta = key < anchorEnd ? oldPitch - mInitialPitch[index] : 0.0;
                    int oldShift = 0;
                    const auto& oldSpectrum = mSearch.bank.spectrumForPitch(
                        key, oldPitch, mRecordedPitches[index], oldShift);
                    mSearch.accumulator.remove(oldSpectrum, oldShift);

                    double bestPitch = oldPitch;
                    // Les contributions des autres triplets et notes sont
                    // constantes pendant cet essai de hauteur.
                    double bestScore = oldEntropy + constructionLambda * oldLocalR
                        + anchorWeight * oldAnchorDelta * oldAnchorDelta;
                    const double lower = mInitialPitch[index] - getTolerance(key);
                    const double upper = mInitialPitch[index] + getTolerance(key);
                    const long long first = static_cast<long long>(std::ceil(lower * 10.0 - 1e-8));
                    const long long last = static_cast<long long>(std::floor(upper * 10.0 + 1e-8));
                    for (long long grid = first; grid <= last; ++grid)
                    {
                        if (terminateThread() || std::chrono::steady_clock::now() >= deadline) return false;
                        const double value = 0.1 * static_cast<double>(grid);
                        int shift = 0;
                        const auto& spectrum = mSearch.bank.spectrumForPitch(
                            key, value, mRecordedPitches[index], shift);
                        const double entropy = mSearch.accumulator.evaluateAddition(spectrum, shift);
                        const double anchorDelta = key < anchorEnd ? value - mInitialPitch[index] : 0.0;
                        const double score = entropy + constructionLambda * localCurvature(key, value)
                            + anchorWeight * anchorDelta * anchorDelta;
                        if (score < bestScore - 1e-10
                            || (std::abs(score - bestScore) <= 1e-12 && value < bestPitch))
                        {
                            bestPitch = value;
                            bestScore = score;
                        }
                    }

                    int committedShift = 0;
                    const auto& committedSpectrum = mSearch.bank.spectrumForPitch(
                        key, bestPitch, mRecordedPitches[index], committedShift);
                    mSearch.accumulator.add(committedSpectrum, committedShift);
                    if (bestPitch != oldPitch)
                    {
                        candidate.pitches[index] = bestPitch;
                        changed = true;
                    }
                    if (progressTick) progressTick();
                }

                rebuildAccumulatorFor(candidate.pitches, active);
                if (!changed) break;
            }

            stage.entropyAfter = mSearch.accumulator.entropy();
            stage.curvatureAfter = computeCurvaturePenalty(candidate.pitches, active);
            stage.elapsedSeconds = std::chrono::duration<double>(
                std::chrono::steady_clock::now() - stageStart).count();
            stage.completed = true;
            candidate.constructionStages.push_back(stage);
            for (int key : keys)
            {
                placed[static_cast<size_t>(key)] = 1;
                candidate.constructionOrder.push_back(key);
            }
            LogD("Candidate %s pitch class %s done: active=%d H=%.8f -> %.8f in %.2f s",
                family.c_str(), pitchClass.first, stage.activeKeyCount,
                stage.entropyBefore, stage.entropyAfter, stage.elapsedSeconds);
        }

        candidate.constructionSeconds += std::chrono::duration<double>(
            std::chrono::steady_clock::now() - candidateStart).count();
        LogD("Candidate %s cumulative pitch-class seed built in %.2f s",
            family.c_str(), candidate.constructionSeconds);
        candidates.push_back(std::move(candidate));
        if (progressTick) progressTick();
        return true;
    };

    auto appendCumulativePitchClassCandidate = [&](const CandidateResult& partition, const std::string& family)
    {
        const auto start = std::chrono::steady_clock::now();
        CandidateResult candidate = partition;
        candidate.id = family;
        std::vector<unsigned char> fixed(static_cast<size_t>(mNumberOfKeys), 0);
        for (int key : partition.constructionOrder)
            if (key >= 0 && key < mNumberOfKeys) fixed[static_cast<size_t>(key)] = 1;
        fixed[static_cast<size_t>(a4)] = 1;
        std::vector<unsigned char> active = fixed;
        // Cycle des quintes à partir de La. Les classes précédentes restent mobiles.
        const std::pair<const char*, int> fifths[] = {
            {"A", 0}, {"E", 7}, {"B", 2}, {"Fsharp", 9}, {"Csharp", 4}, {"Gsharp", 11},
            {"Eb", 6}, {"Bb", 1}, {"F", 8}, {"C", 3}, {"G", 10}, {"D", 5}
        };
        const double radius = mParameters && mParameters->hasDoubleParameter("windowCents")
            ? std::max(0.1, mParameters->getDoubleParameter("windowCents")) : 3.0;
        const double scale = mParameters && mParameters->hasDoubleParameter("scale")
            ? mParameters->getDoubleParameter("scale") : 1.0;
        const int noGain = mParameters && mParameters->hasIntParameter("maxNoGainCycles")
            ? std::max(1, mParameters->getIntParameter("maxNoGainCycles")) : 1;
        const auto previousContext = mSearch.sweepTraceContext;
        mSearch.sweepTraceContext = family;
        for (const auto& pitchClass : fifths)
        {
            if (terminateThread() || std::chrono::steady_clock::now() >= deadline)
            { mSearch.sweepTraceContext = previousContext; return false; }
            std::vector<int> added;
            for (int key = 0; key < mNumberOfKeys; ++key)
            {
                if (!active[static_cast<size_t>(key)] && ((key - a4 - pitchClass.second) % 12 + 12) % 12 == 0)
                {
                    active[static_cast<size_t>(key)] = 1;
                    added.push_back(key);
                }
            }
            if (added.empty()) continue;
            CandidateResult::ConstructionStage stage;
            stage.id = std::string("pc2-") + pitchClass.first;
            MessageHandler::send<MessageCaluclationProgress>(
                MessageCaluclationProgress::CALCULATION_STATUS_UPDATED, 0.0,
                QString("Construction %1 · quinte %2 · %3 touches actives")
                    .arg(QString::fromStdString(family)).arg(QString::fromLatin1(pitchClass.first))
                    .arg(static_cast<int>(std::count(active.begin(), active.end(), 1))));
            stage.activeKeyCount = static_cast<int>(std::count(active.begin(), active.end(), 1));
            rebuildAccumulatorFor(candidate.pitches, active);
            stage.entropyBefore = mSearch.accumulator.entropy();
            stage.curvatureBefore = computeCurvaturePenalty(candidate.pitches, active);
            const auto stageStart = std::chrono::steady_clock::now();
            double h = stage.entropyBefore, r = stage.curvatureBefore;
            const bool ok = optimizePass(candidate.pitches, active, 2e-5, radius, scale, noGain,
                deadline, h, r, {}, false, 1, 0, 0.1, &fixed);
            if (!ok) { mSearch.sweepTraceContext = previousContext; return false; }
            stage.entropyAfter = h;
            stage.curvatureAfter = r;
            stage.elapsedSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - stageStart).count();
            stage.completed = true;
            candidate.constructionStages.push_back(stage);
            candidate.constructionOrder.insert(candidate.constructionOrder.end(), added.begin(), added.end());
            LogD("Candidate %s cumulative fifths %s: active=%d H=%.8f -> %.8f R=%.3f -> %.3f",
                family.c_str(), pitchClass.first, stage.activeKeyCount, stage.entropyBefore, h, stage.curvatureBefore, r);
        }
        mSearch.sweepTraceContext = previousContext;
        candidate.constructionSeconds += std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        candidates.push_back(std::move(candidate));
        if (progressTick) progressTick();
        return true;
    };

    const bool compactSeeds = mParameters && mParameters->hasStringParameter("searchMode")
        && mParameters->getStringParameter("searchMode") == "compact";
    if (compactSeeds)
        return appendFamilyCandidate(c2, "C2");
    const std::string seedMode = mParameters && mParameters->hasStringParameter("searchMode")
        ? mParameters->getStringParameter("searchMode") : "";
    const bool reducedSeeds = seedMode == "reduced" || seedMode == "window15"
        || seedMode == "window20";
    if (!reducedSeeds && !appendFamilyCandidate(c1, "C1")) return false;
    if (!appendFamilyCandidate(c2, "C2")) return false;
    if (!reducedSeeds && !appendFamilyCandidate(c3, "C3")) return false;
    const std::vector<std::pair<const char*, int>> c3PitchClassOrder = {
        {"A", 0}, {"F", -16}, {"C", -9}, {"G", -14}, {"D", -7}, {"E", -5},
        {"B", -10}, {"Fsharp", -15}, {"Csharp", -8}, {"Gsharp", -13}, {"Eb", -6}, {"Bb", -11}
    };
    const std::vector<std::pair<const char*, int>> c2PitchClassOrder = {
        {"A", 0}, {"D", -7}, {"G", -2}, {"C", -9}, {"F", -4}, {"Bb", -11},
        {"Eb", -6}, {"Gsharp", -13}, {"Csharp", -8}, {"Fsharp", -15}, {"B", -10}, {"E", -5}
    };
    if (!appendPitchClassCandidate(c3, "C3pc", c3PitchClassOrder)) return false;
    if (!appendPitchClassCandidate(c2, "C2pc", c2PitchClassOrder)) return false;
    if (!reducedSeeds && !appendCumulativePitchClassCandidate(c2, "C2pc2")) return false;
    if (!reducedSeeds && !appendCumulativePitchClassCandidate(c3, "C3pc2")) return false;
    return true;
}

bool EntropyMinimizer::runCandidateComparison(std::vector<CandidateResult>& candidates,
    const std::vector<const Key::SpectrumType*>& bankSources,
    double mollifierScale, double maxBassWidth, double windowCents,
    int maxNoGainCycles, std::chrono::steady_clock::time_point deadline,
    const std::function<void()>& progressTick)
{
    using Clock = std::chrono::steady_clock;
    const auto stopped = [&]() { return terminateThread() || Clock::now() >= deadline; };
    const std::vector<unsigned char> active(static_cast<size_t>(mNumberOfKeys), 1);
    const std::string lambdaMode = mParameters && mParameters->hasStringParameter("comparisonLambda")
        ? mParameters->getStringParameter("comparisonLambda") : "production";
    const std::string searchMode = mParameters && mParameters->hasStringParameter("searchMode")
        ? mParameters->getStringParameter("searchMode") : "";
    const bool windowCompare = searchMode == "window15" || searchMode == "window20";
    const double referenceLambda = windowCompare && mParameters->hasDoubleParameter("lambda")
        ? mParameters->getDoubleParameter("lambda") : lambdaMode == "strong" ? 5e-5 : 2e-5;
    const std::vector<double> lambdas = lambdaMode == "strong" ? std::vector<double>{5e-5}
        : lambdaMode == "all" ? std::vector<double>{1e-5, 2e-5, 5e-5}
        : std::vector<double>{1e-5, 2e-5};
    const double scales[] = {4.0, 3.0, 2.0, 1.0};
    const std::string scaleMode = mParameters && mParameters->hasStringParameter("multiScale")
        ? mParameters->getStringParameter("multiScale") : "medium";
    using ScaleIndices = std::vector<size_t>;
    const std::vector<ScaleIndices> scaleVariants = scaleMode == "compare134"
        ? std::vector<ScaleIndices>{{3}, {1, 3}, {0, 2, 3}}
        : scaleMode == "two" ? std::vector<ScaleIndices>{{2, 3}}
        : scaleMode == "off" ? std::vector<ScaleIndices>{{3}}
        : scaleMode == "three" ? std::vector<ScaleIndices>{{1, 3}}
        : std::vector<ScaleIndices>{{0, 2, 3}};
    ScaleIndices activeScales;
    const bool compact = mParameters && mParameters->hasStringParameter("searchMode")
        && mParameters->getStringParameter("searchMode") == "compact";
    const bool reduced = mParameters && mParameters->hasStringParameter("searchMode")
        && mParameters->getStringParameter("searchMode") == "reduced";
    const double acceptTol = 1e-10;
    std::vector<KeyShiftBank> banks(4);
    std::vector<bool> built(banks.size(), false);
    for (const auto& variant : scaleVariants)
    for (size_t s : variant)
    {
        if (built[s]) continue;
        if (stopped() || !banks[s].build(bankSources, mRecordedPitches,
            mollifierScale * scales[s], maxBassWidth)) return false;
        built[s] = true;
    }

    // Each bank is built from the same source spectra. Restore the regular
    // bank after each operation, including when a deadline is reached.
    auto atScale = [&](size_t scale, const std::function<bool()>& operation)
    {
        std::swap(mSearch.bank, banks[scale]);
        const bool ok = operation();
        std::swap(mSearch.bank, banks[scale]);
        return ok;
    };
    auto inBounds = [&](int key, double value)
    {
        return std::abs(value - mInitialPitch[static_cast<size_t>(key)]) <= getTolerance(key) + 1e-9;
    };
    auto evaluate = [&](const std::vector<double>& curve, double lambda)
    {
        rebuildAccumulatorFor(curve, active);
        return computeObjective(mSearch.accumulator.entropy(), computeCurvaturePenalty(curve, active), lambda, curve, active);
    };
    int breakKey = searchBreakKey();
    breakKey = std::max(1, std::min(mNumberOfKeys - 1, breakKey));
    const auto transitions = curvatureTransitions(breakKey);
    auto localCurvature = [&](const std::vector<double>& curve, int key, double value)
    {
        double result = 0.0;
        for (int center = std::max(1, key - 1); center <= std::min(mNumberOfKeys - 2, key + 1); ++center)
        {
            const auto pitch = [&](int k) { return k == key ? value : curve[static_cast<size_t>(k)]; };
            const double d = pitch(center + 1) - 2.0 * pitch(center) + pitch(center - 1);
            result += transitions.weight(center) * d * d;
        }
        return result;
    };
    using Point = std::pair<double, double>; // pitch, J
    auto profile = [&](std::vector<double>& curve, int key, double lambda,
                       double radius, double step, std::vector<Point>& points)
    {
        points.clear();
        const size_t index = static_cast<size_t>(key);
        const double original = curve[index];
        const double fixedCurvature = computeCurvaturePenalty(curve, active) - localCurvature(curve, key, original);
        const double fixedAnchor = bassAnchorWeight() * computeBassAnchorPenalty(curve, active);
        const double anchorWeight = bassAnchorWeight();
        int oldShift = 0;
        const auto& oldSpectrum = mSearch.bank.spectrumForPitch(key, original, mRecordedPitches[index], oldShift);
        mSearch.accumulator.remove(oldSpectrum, oldShift);
        const double lo = std::max(mInitialPitch[index] - getTolerance(key), original - radius);
        const double hi = std::min(mInitialPitch[index] + getTolerance(key), original + radius);
        const int first = static_cast<int>(std::ceil((lo - original) / step - 1e-8));
        const int last = static_cast<int>(std::floor((hi - original) / step + 1e-8));
        for (int n = first; n <= last && !stopped(); ++n)
        {
            const double value = original + n * step;
            if (!inBounds(key, value)) continue;
            int shift = 0;
            const auto& spectrum = mSearch.bank.spectrumForPitch(key, value, mRecordedPitches[index], shift);
            points.emplace_back(value, mSearch.accumulator.evaluateAddition(spectrum, shift)
                + lambda * (fixedCurvature + localCurvature(curve, key, value))
                + fixedAnchor + anchorWeight * (key < bassAnchorEnd() ? (value - mInitialPitch[index]) * (value - mInitialPitch[index])
                    - (original - mInitialPitch[index]) * (original - mInitialPitch[index]) : 0.0));
        }
        curve[index] = original;
        int shift = 0;
        const auto& restored = mSearch.bank.spectrumForPitch(key, original, mRecordedPitches[index], shift);
        mSearch.accumulator.add(restored, shift);
        return !stopped();
    };
    auto bestPoint = [](const std::vector<Point>& points)
    {
        Point best = points.front();
        for (const auto& p : points)
            if (p.second < best.second - 1e-12
                || (std::abs(p.second - best.second) <= 1e-12 && p.first < best.first)) best = p;
        return best;
    };
    auto cd = [&](std::vector<double>& curve, double lambda, double radius,
                  double scale, int order, int sweeps, double step = 0.1)
    {
        double h = 0.0, r = 0.0;
        mSearch.pitch = curve;
        return optimizePass(curve, active, lambda, radius, scale, std::max(1, maxNoGainCycles),
            deadline, h, r, {}, true, order, sweeps, step);
    };
    auto bestFirst = [&](std::vector<double>& curve, double lambda, double scale, int order, int variant)
    {
        struct Move { int key; double gain; double pitch; };
        auto byGain = [](const Move& a, const Move& b)
        { return a.gain != b.gain ? a.gain > b.gain : a.key < b.key; };
        for (int cycle = 0; cycle < 10 && !stopped(); ++cycle)
        {
            const double before = evaluate(curve, lambda);
            std::vector<Move> moves;
            for (int key = 0; key < mNumberOfKeys; ++key)
            {
                if (key == mKeyNumberOfA4) continue;
                std::vector<Point> points;
                if (!profile(curve, key, lambda, 15.0, 0.5, points)) return false;
                if (!points.empty())
                {
                    const auto best = bestPoint(points);
                    moves.push_back({key, before - best.second, best.first});
                }
            }
            std::sort(moves.begin(), moves.end(), byGain);
            const size_t count = variant == 1 ? std::min<size_t>(1, moves.size()) :
                (variant == 2 ? std::min<size_t>(12, moves.size()) :
                    (cycle == 0 ? moves.size() : std::min<size_t>(12, moves.size())));
            if (variant == 2 && cycle > 0) // VarC-12, simultaneous move
            {
                const auto saved = curve;
                for (size_t i = 0; i < count; ++i)
                    if (moves[i].gain > 1e-8) curve[static_cast<size_t>(moves[i].key)] = moves[i].pitch;
                if (evaluate(curve, lambda) > before + 1e-12)
                {
                    curve = saved;
                    if (!moves.empty() && moves.front().gain > 1e-8)
                        curve[static_cast<size_t>(moves.front().key)] = moves.front().pitch;
                }
            }
            else
            {
                for (size_t i = 0; i < count && !stopped(); ++i)
                {
                    const int key = moves[i].key;
                    const double current = evaluate(curve, lambda);
                    std::vector<Point> points;
                    if (!profile(curve, key, lambda, 15.0, 0.5, points)) return false;
                    if (points.empty()) continue;
                    const auto best = bestPoint(points);
                    if (current - best.second > 1e-8) curve[static_cast<size_t>(key)] = best.first;
                }
            }
            if (!cd(curve, lambda, 2.5, scale, order, 1)) return false;
            if (evaluate(curve, lambda) >= before - 1e-7) break;
        }
        return !stopped() && cd(curve, lambda, 2.5, scale, order, 30);
    };
    auto m2 = [&](std::vector<double>& curve, double lambda, double scale, int order)
    {
        struct Minimum { int key; double pitch; double delta; };
        std::vector<Minimum> minima;
        const double base = evaluate(curve, lambda);
        for (int key = 0; key < mNumberOfKeys; ++key)
        {
            if (key == mKeyNumberOfA4) continue;
            std::vector<Point> points;
            if (!profile(curve, key, lambda, 15.0, 0.5, points)) return false;
            if (points.size() < 3) continue;
            const auto global = bestPoint(points);
            auto bounds = std::minmax_element(points.begin(), points.end(),
                [](const Point& a, const Point& b) { return a.second < b.second; });
            const double range = bounds.second->second - bounds.first->second;
            for (size_t i = 1; i + 1 < points.size(); ++i)
            {
                const auto& p = points[i];
                if (std::abs(p.first - global.first) < 0.5 - 1e-9
                    || std::abs(p.first - curve[static_cast<size_t>(key)]) < 0.5 - 1e-9
                    || p.second > points[i-1].second || p.second >= points[i+1].second) continue;
                double left = p.second, right = p.second;
                for (size_t j = i; j > 0; --j)
                {
                    if (points[j-1].second < p.second) break;
                    left = std::max(left, points[j-1].second);
                }
                for (size_t j = i+1; j < points.size(); ++j)
                {
                    if (points[j].second < p.second) break;
                    right = std::max(right, points[j].second);
                }
                const double prominence = std::min(left, right) - p.second;
                if (prominence >= 0.1 * range && prominence > 1e-6)
                    minima.push_back({key, p.first, p.second - base});
            }
        }
        std::sort(minima.begin(), minima.end(), [&](const Minimum& a, const Minimum& b)
        {
            if (a.delta != b.delta) return a.delta < b.delta;
            if (a.key != b.key) return a.key < b.key;
            return std::abs(a.pitch - curve[static_cast<size_t>(a.key)])
                < std::abs(b.pitch - curve[static_cast<size_t>(b.key)]);
        });
        const auto original = curve;
        auto bestCurve = curve;
        double best = base;
        for (size_t i = 0; i < std::min<size_t>(3, minima.size()) && !stopped(); ++i)
        {
            auto trial = original;
            trial[static_cast<size_t>(minima[i].key)] = minima[i].pitch;
            if (!cd(trial, lambda, 2.5, scale, order, 30)) return false;
            const double j = evaluate(trial, lambda);
            if (j < best - acceptTol) { best = j; bestCurve = std::move(trial); }
        }
        curve = std::move(bestCurve);
        return !stopped();
    };

    const auto seeds = candidates;
    std::vector<CandidateResult> results;
    auto run = [&](const CandidateResult& seed, const std::string& method,
                   const std::string& id, double lambda, int order, CandidateResult& result)
    {
        result = seed;
        result.id = id;
        result.sourceId = seed.id;
        result.method = method;
        result.sweepOrder = order == 5 ? "O5b" : "O1";
        result.optimizationLambda = lambda;
        result.seedPitches = seed.pitches;
        result.lambdaPasses.clear(); result.mollifierScalesByPass.clear();
        result.entropyByPass.clear(); result.curvatureByPass.clear();
        result.completed = false; result.evaluated = false;
        const auto start = Clock::now();
        mSearch.sweepTraceContext = id;
        const bool isM2 = method == "M2-PostCD" || method == "M2-PostA+";
        const bool isF2 = method == "F2_W10_Post";
        const ScaleIndices runScales = (isM2 || isF2) ? ScaleIndices{3} : activeScales;
        for (size_t step = 0; step < runScales.size(); ++step)
        {
            const size_t s = runScales[step];
            const double scale = mollifierScale * scales[s];
            MessageHandler::send<MessageCaluclationProgress>(
                MessageCaluclationProgress::CALCULATION_STATUS_UPDATED, 0.0,
                QString("%1 · %2 · λ=%3 · %4 · échelle %5/%7 (×%6)")
                    .arg(QString::fromStdString(id))
                    .arg(QString::fromStdString(method))
                    .arg(lambda, 0, 'g', 3)
                    .arg(order == 5 ? "O5b" : "O1")
                    .arg(static_cast<int>(step + 1))
                    .arg(scales[s], 0, 'g', 3)
                    .arg(static_cast<int>(runScales.size())));
            const bool ok = atScale(s, [&]()
            {
                bool ok = false;
                if (isF2) ok = cd(result.pitches, lambda, 10.0, scale, order, 60, 1.0)
                    && cd(result.pitches, lambda, 3.0, scale, order, 120, 0.1);
                else if (isM2) ok = m2(result.pitches, lambda, scale, order);
                else if (method == "CD" || method == "Final") ok = cd(result.pitches, lambda, windowCents, scale, order, 30);
                else
                {
                    const int variant = method == "VarC1" ? 1 : method == "VarC-12" ? 2 : 0;
                    ok = bestFirst(result.pitches, lambda, scale, order, variant);
                }
                if (ok) rebuildAccumulatorFor(result.pitches, active);
                return ok;
            });
            if (!ok) return false;
            result.lambdaPasses.push_back(lambda);
            result.mollifierScalesByPass.push_back(scale);
            result.entropyByPass.push_back(mSearch.accumulator.entropy());
            result.curvatureByPass.push_back(computeCurvaturePenalty(result.pitches, active));
        }
        result.entropy = result.entropyByPass.back();
        result.curvature = result.curvatureByPass.back();
        result.objective = computeObjective(result.entropy, result.curvature, referenceLambda, result.pitches, active);
        result.evaluated = result.completed = true;
        atScale(3, [&]()
        {
            rebuildAccumulatorFor(result.seedPitches, active);
            result.initialEntropy = mSearch.accumulator.entropy();
            return true;
        });
        result.elapsedSeconds = std::chrono::duration<double>(Clock::now() - start).count();
        if (!mCommunSpectra.empty())
        {
            const auto saved = mSearch.pitch;
            mSearch.pitch = result.pitches;
            setAllSpectralComponentsCommun();
            result.commonEntropy = computeEntropyCommun();
            mSearch.pitch = saved;
        }
        LogI("Comparison %s done: lambda=%.6g H=%.8f R_Break=%.3f J_ref=%.8f",
            id.c_str(), lambda, result.entropy, result.curvature, result.objective);
        if (progressTick) progressTick();
        return true;
    };
    const bool postCompare = mParameters && mParameters->hasStringParameter("searchMode")
        && mParameters->getStringParameter("searchMode") == "postcompare";
    if (searchMode == "window10post" || searchMode == "window6post")
    {
        // La fenêtre varie pour Final. Les deux post-traitements repartent
        // chacun d'une copie de ce même résultat avec leurs réglages habituels.
        const int maxWindow = searchMode == "window6post" ? 6 : 10;
        for (int w = 1; w <= maxWindow; ++w)
        {
            windowCents = static_cast<double>(w);
            const std::string windowSuffix = std::string("_W") + (w < 10 ? "0" : "") + std::to_string(w);
            for (const auto& variant : scaleVariants)
            {
                activeScales = variant;
                const std::string scaleSuffix = scaleMode != "compare134" ? ""
                    : variant.size() == 1 ? "_S1" : variant.size() == 2 ? "_S3" : "_S4";
                for (double lambda : lambdas)
                for (int order : {1, 5})
                for (const auto& seed : seeds)
                {
                    if (stopped()) { candidates = std::move(results); return false; }
                    const std::string suffix = (lambda == 1e-5 ? "_L1" : lambda == 2e-5 ? "_L2" : "_L5")
                        + std::string(order == 1 ? "_O1" : "_O5b") + scaleSuffix + windowSuffix;
                    CandidateResult final;
                    if (!run(seed, "Final", seed.id + "_Final" + suffix, lambda, order, final))
                    { candidates = std::move(results); return false; }
                    results.push_back(final);
                    for (const std::string method : {"F2_W10_Post", "M2-PostCD"})
                    {
                        CandidateResult post;
                        const std::string label = method == "M2-PostCD" ? "M2_Post" : method;
                        if (!run(final, method, seed.id + "_" + label + suffix, lambda, order, post))
                        { candidates = std::move(results); return false; }
                        results.push_back(std::move(post));
                    }
                    // A+ part du candidat initial. M2-PostA+ repart de sa sortie.
                    CandidateResult aPlus;
                    if (!run(seed, "A+", seed.id + "_A+" + suffix, lambda, order, aPlus))
                    { candidates = std::move(results); return false; }
                    results.push_back(aPlus);
                    CandidateResult m2AfterA;
                    if (!run(aPlus, "M2-PostA+", seed.id + "_M2_PostA+" + suffix, lambda, order, m2AfterA))
                    { candidates = std::move(results); return false; }
                    results.push_back(std::move(m2AfterA));
                    if (seed.id == "C1" || seed.id == "C2" || seed.id == "C3")
                    {
                        for (const std::string method : {"VarC1", "VarC-12"})
                        {
                            CandidateResult variantResult;
                            if (!run(seed, method, seed.id + "_" + method + suffix, lambda, order, variantResult))
                            { candidates = std::move(results); return false; }
                            results.push_back(std::move(variantResult));
                        }
                    }
                }
            }
        }
        candidates = std::move(results);
        return true;
    }
    if (windowCompare)
    {
        const int maxWindow = searchMode == "window20" ? 20 : 15;
        // Every window starts from the same seeds. Visit narrow windows first.
        for (int w = 1; w <= maxWindow; ++w)
        {
            windowCents = static_cast<double>(w);
            for (const auto& variant : scaleVariants)
            {
                activeScales = variant;
                const std::string scaleSuffix = scaleMode != "compare134"
                    ? (variant.size() == 1 ? "_S1" : "_SM")
                    : variant.size() == 1 ? "_S1" : variant.size() == 2 ? "_S3" : "_S4";
                for (const auto& seed : seeds)
                {
                    if (stopped()) { candidates = std::move(results); return false; }
                    CandidateResult result;
                    const std::string id = seed.id + "_Final_W" + (w < 10 ? "0" : "")
                        + std::to_string(w) + scaleSuffix;
                    if (!run(seed, "Final", id, referenceLambda, 1, result))
                    { candidates = std::move(results); return false; }
                    results.push_back(std::move(result));
                }
            }
        }
        candidates = std::move(results);
        return true;
    }
    // Interleave methods and seeds so a time-limited run still covers the comparison.
    for (const auto& variant : scaleVariants)
    {
    activeScales = variant;
    const std::string scaleSuffix = scaleMode != "compare134" ? ""
        : variant.size() == 1 ? "_S1" : variant.size() == 2 ? "_S3" : "_S4";
    for (double lambda : lambdas)
    {
        for (int order : {1, 5})
        {
            for (const auto& seed : seeds)
            {
                if (compact && (order != 1 || (seed.id != "C2" && seed.id != "C5-LS"))) continue;
                if (reduced && (order != 1 || (seed.id != "C2" && seed.id != "C5-LS"
                    && seed.id != "C2pc" && seed.id != "C3pc"))) continue;
                if (stopped()) { candidates = std::move(results); return false; }
                const std::string suffix = (lambda == 1e-5 ? "_L1" : lambda == 2e-5 ? "_L2" : "_L5")
                    + std::string(order == 1 ? "_O1" : "_O5b") + scaleSuffix;
                CandidateResult cdResult, aResult;
                if (postCompare)
                {
                    if (!run(seed, "Final", seed.id + "_Final" + suffix, lambda, order, cdResult))
                    { candidates = std::move(results); return false; }
                    results.push_back(cdResult);
                    for (const std::string method : {"F2_W10_Post", "M2-PostCD"})
                    {
                        CandidateResult post;
                        const std::string label = method == "M2-PostCD" ? "M2_Post" : method;
                        if (!run(cdResult, method, seed.id + "_" + label + suffix, lambda, order, post))
                        { candidates = std::move(results); return false; }
                        results.push_back(std::move(post));
                    }
                    continue;
                }
                if (reduced)
                {
                    if (!run(seed, "Final", seed.id + "_Final" + suffix, lambda, order, cdResult))
                    { candidates = std::move(results); return false; }
                    results.push_back(std::move(cdResult));
                    continue;
                }
                if (compact)
                {
                    if (!run(seed, "A+", seed.id + "_A+" + suffix, lambda, order, aResult))
                    { candidates = std::move(results); return false; }
                    results.push_back(std::move(aResult));
                    continue;
                }
                if (seed.id == "C5-LS")
                {
                    if (!run(seed, "A+", seed.id + "_A+" + suffix, lambda, order, aResult))
                    { candidates = std::move(results); return false; }
                    results.push_back(aResult);
                    continue;
                }
                if (!run(seed, "CD", seed.id + "_CD" + suffix, lambda, order, cdResult))
                { candidates = std::move(results); return false; }
                results.push_back(cdResult);
                if (seed.id == "C0") continue;
                if (!run(seed, "A+", seed.id + "_A+" + suffix, lambda, order, aResult))
                { candidates = std::move(results); return false; }
                results.push_back(aResult);
                for (const auto& base : {std::make_pair(std::string("M2-PostCD"), cdResult),
                                         std::make_pair(std::string("M2-PostA+"), aResult)})
                {
                    CandidateResult result;
                    if (!run(base.second, base.first, seed.id + "_" + base.first + suffix,
                        lambda, order, result))
                    { candidates = std::move(results); return false; }
                    results.push_back(std::move(result));
                }
                if (seed.id == "C1" || seed.id == "C2" || seed.id == "C3")
                {
                    for (const std::string method : {"VarC1", "VarC-12"})
                    {
                        CandidateResult variant;
                        if (!run(seed, method, seed.id + "_" + method + suffix, lambda, order, variant))
                        { candidates = std::move(results); return false; }
                        results.push_back(std::move(variant));
                    }
                }
            }
        }
    }
    }
    candidates = std::move(results);
    return true;
}

//-----------------------------------------------------------------------------
//           Compute the entropy of the current accumulator content
//-----------------------------------------------------------------------------

///////////////////////////////////////////////////////////////////////////////
/// \brief Compute the entropy of the current normalized accumulator content
/// \return Numerical value of the entropy
///////////////////////////////////////////////////////////////////////////////

double EntropyMinimizer::computeEntropy()
{
    return mSearch.accumulator.entropy();
}

//-----------------------------------------------------------------------------
//               Entropy minimization (the very center of the EPT)
//-----------------------------------------------------------------------------

///////////////////////////////////////////////////////////////////////////////
/// \brief Entropy minimizer
///
/// This function is probably the most important one in the EPT. Here the
/// Monte Carlo process is carried out in order to minize the entropy of
/// the superposed spectra.
///
/// We have here a so-called zero-temperature Monte Carlo algorithm. This means
/// that a move is accepted if the entropy goes down and rejected otherwise.
/// The fluctuations are in principle arbitrary. Here we consider two types of
/// fluctuations. (a) select a key and vary its pitch randomly, and (b)
/// select a key and vary all pitches either to the left or to the right
/// randomly by the same amount. These two 'methods' are stochastically mixed
/// with a 'methodRatio' which varies slowly as time proceeds. It turns out
/// that this greatly reduces the computation time.
///////////////////////////////////////////////////////////////////////////////

void EntropyMinimizer::minimizeEntropyDeterministic()
{
    freezeSearchInputs();
    using Clock = std::chrono::steady_clock;
    const auto runStart = Clock::now();
    mSearch.sweepTrace.clear();
    mSearch.sweepTraceContext.clear();
    double timeBudgetSeconds = 18000.0;
    double windowCents = 3.0;
    double toleranceScale = 1.0;
    double mollifierScale = 1.0;
    double maxBassWidth = 50.0;
    int maxNoGainCycles = 1;
    double lambda = 2e-5;
    std::vector<double> lambdaSchedule;
    const bool reducedMode = mParameters && mParameters->hasStringParameter("searchMode")
        && mParameters->getStringParameter("searchMode") == "reduced";
    const bool compareMethods = !mParameters || !mParameters->hasStringParameter("searchMode")
        || mParameters->getStringParameter("searchMode") != "standard";
    const bool useMultiScale = compareMethods && (!mParameters || !mParameters->hasStringParameter("multiScale")
        || mParameters->getStringParameter("multiScale") != "off");
    const std::string scaleMode = useMultiScale && mParameters && mParameters->hasStringParameter("multiScale")
        ? mParameters->getStringParameter("multiScale") : "";
    const std::vector<double> mollifierScaleSchedule = !useMultiScale
        ? std::vector<double>{1.0} : scaleMode == "three" || scaleMode == "compare134"
        ? std::vector<double>{3.0, 1.0} : std::vector<double>{4.0, 2.0, 1.0};
    if (mParameters)
    {
        if (mParameters->hasDoubleParameter("timeBudgetSeconds"))
            timeBudgetSeconds = std::max(1.0, mParameters->getDoubleParameter("timeBudgetSeconds"));
        if (mParameters->hasDoubleParameter("windowCents"))
            windowCents = std::max(0.1, mParameters->getDoubleParameter("windowCents"));
        if (mParameters->hasDoubleParameter("toleranceScale"))
            toleranceScale = mParameters->getDoubleParameter("toleranceScale");
        if (mParameters->hasDoubleParameter("scale"))
            mollifierScale = mParameters->getDoubleParameter("scale");
        if (mParameters->hasDoubleParameter("maxBassWidth"))
            maxBassWidth = mParameters->getDoubleParameter("maxBassWidth");
        if (mParameters->hasIntParameter("maxNoGainCycles"))
            maxNoGainCycles = std::max(1, mParameters->getIntParameter("maxNoGainCycles"));
        if (mParameters->hasDoubleParameter("lambda"))
            lambda = mParameters->getDoubleParameter("lambda");
        if (mParameters->hasStringParameter("lambdaSchedule"))
        {
            const std::string raw = mParameters->getStringParameter("lambdaSchedule");
            std::stringstream stream(raw);
            std::string token;
            bool valid = true;
            while (std::getline(stream, token, ','))
            {
                try
                {
                    size_t consumed = 0;
                    const double value = std::stod(token, &consumed);
                    while (consumed < token.size() && std::isspace(static_cast<unsigned char>(token[consumed]))) ++consumed;
                    if (consumed != token.size() || !std::isfinite(value) || value < 0.0 || value > 5e-4
                        || (!lambdaSchedule.empty() && value <= lambdaSchedule.back()))
                    { valid = false; break; }
                    lambdaSchedule.push_back(value);
                }
                catch (...) { valid = false; break; }
            }
            if (!valid)
            {
                LogE("Invalid lambdaSchedule; expected finite, non-negative, strictly increasing values in [0, 5e-4]. Using scalar lambda.");
                lambdaSchedule.clear();
            }
        }
    }
    if (!std::isfinite(lambda) || lambda < 0.0 || lambda > 5e-4)
    {
        LogE("Invalid lambda; using default 2e-5.");
        lambda = 2e-5;
    }
    if (lambdaSchedule.empty()) lambdaSchedule.push_back(lambda);
    const bool strongComparison = mParameters && mParameters->hasStringParameter("comparisonLambda")
        && mParameters->getStringParameter("comparisonLambda") == "strong";
    const bool allComparison = mParameters && mParameters->hasStringParameter("comparisonLambda")
        && mParameters->getStringParameter("comparisonLambda") == "all";
    const bool windowCompare = mParameters && mParameters->hasStringParameter("searchMode")
        && (mParameters->getStringParameter("searchMode") == "window15"
            || mParameters->getStringParameter("searchMode") == "window20");
    const bool windowPostCompare = mParameters && mParameters->hasStringParameter("searchMode")
        && (mParameters->getStringParameter("searchMode") == "window10post"
            || mParameters->getStringParameter("searchMode") == "window6post");
    const bool seedsOnly = mParameters && mParameters->hasStringParameter("searchMode")
        && mParameters->getStringParameter("searchMode") == "seedsOnly";
    const double selectionLambda = (windowCompare || seedsOnly) ? lambda
        : compareMethods ? (strongComparison ? 5e-5 : 2e-5) : lambdaSchedule.back();
    EntropyEvaluatorManager::getInstance().setObjectiveReference(
        selectionLambda, bassAnchorWeight(), bassAnchorEnd(), mInitialPitch);
    std::vector<const Key::SpectrumType*> bankSources;
    bankSources.reserve(static_cast<size_t>(mNumberOfKeys));
    for (int k = 0; k < mNumberOfKeys; ++k)
        bankSources.push_back(&mKeys[k].getSpectrumCalculate());
    const auto deadline = runStart + std::chrono::milliseconds(
        static_cast<long long>(timeBudgetSeconds * 1000.0));
    std::ostringstream scheduleText;
    for (size_t i = 0; i < lambdaSchedule.size(); ++i)
    {
        if (i > 0) scheduleText << ',';
        scheduleText << lambdaSchedule[i];
    }
    std::ostringstream scaleScheduleText;
    for (size_t i = 0; i < mollifierScaleSchedule.size(); ++i)
    {
        if (i > 0) scaleScheduleText << ',';
        scaleScheduleText << mollifierScaleSchedule[i];
    }
    if (scaleMode == "compare134")
    {
        scaleScheduleText.str("");
        scaleScheduleText << "1 / 3>1 / 4>2>1";
    }
    LogI("Deterministic VNS setup: budget=%.0f s, window=%.1f cents, toleranceScale=%.3f, maxNoGainCycles=%d, lambdaSchedule=[%s], mollifierScaleSchedule=[%s]",
        timeBudgetSeconds, windowCents, toleranceScale, maxNoGainCycles,
        scheduleText.str().c_str(), scaleScheduleText.str().c_str());
    MessageHandler::send<MessageCaluclationProgress>(
        MessageCaluclationProgress::CALCULATION_METHOD_UPDATED, 0.0,
        [&]() -> QString
        {
            const QString scales = QString::fromStdString(scaleScheduleText.str());
            const QString tolerance = QString::number(toleranceScale, 'g', 3);
            const QString window = QString::number(windowCents, 'f', 1);
            if (seedsOnly)
                return QString("Candidats seuls · sans optimisation globale · λ=%1").arg(lambda, 0, 'g', 4);
            if (windowPostCompare)
                return QString("Fenêtres CD ±1 à ±%1 c · Final, A+, VarC et post-traitements · échelles [%2] · tolérance ×%3")
                    .arg(mParameters->getStringParameter("searchMode") == "window6post" ? 6 : 10)
                    .arg(scales, tolerance);
            if (windowCompare)
                return QString("Comparaison des fenêtres CD · ±1 à ±%1 c · 4 départs · O1 · λ=%2 · échelles [%3] · tolérance ×%4")
                    .arg(mParameters->getStringParameter("searchMode") == "window20" ? 20 : 15)
                    .arg(lambda, 0, 'g', 4).arg(scales, tolerance);
            if (reducedMode)
                return QString("Comparaison réduite V2 · 4 départs · O1 · λ=2e-5 · échelles [%1] · tolérance ×%2 · fenêtre CD ±%3 c")
                    .arg(scales, tolerance, window);
            if (compareMethods && mParameters && mParameters->hasStringParameter("searchMode")
                && mParameters->getStringParameter("searchMode") == "compact")
                return QString("Comparaison C2 / C5-LS · A+ · O1 · λ selon réglage · échelles [%1] · tolérance ×%2 · fenêtre CD ±%3 c")
                    .arg(scales, tolerance, window);
            if (compareMethods)
                return QString("Comparaison CD / A+ / VarC / M2 / C5-LS · O1/O5b · λ selon réglage · échelles [%1] · tolérance ×%2 · fenêtre CD ±%3 c")
                    .arg(scales, tolerance, window);
            return QString("V2 déterministe · C0/C1/C2/C3/C3pc/C2pc · fenêtre ±%1 c · tolérance ×%2 · mollif. ×%3, cap %4 c · λ=[%5] · arrêt après %6 cycle(s) sans gain")
                .arg(window, tolerance, QString::number(mollifierScale, 'g', 3),
                    QString::number(maxBassWidth, 'g', 3),
                    QString::fromStdString(scheduleText.str()), QString::number(maxNoGainCycles));
        }());

    double searchProgress = 0.15;
    showCalculationProgress(searchProgress);
    size_t generatedCandidateProgressSteps = 0;
    size_t completedGlobalPasses = 0;
    size_t totalGlobalPasses = 1;
    const auto setProgressAtLeast = [&searchProgress](double value)
    {
        if (value > searchProgress)
        {
            searchProgress = std::min(0.98, value);
            MessageHandler::send<MessageCaluclationProgress>(
                MessageCaluclationProgress::CALCULATION_PROGRESSED, searchProgress);
        }
    };
    const std::function<void()> generationProgressTick = [&]()
    {
        ++generatedCandidateProgressSteps;
        setProgressAtLeast(std::min(0.55, 0.15 + 0.10 * generatedCandidateProgressSteps));
    };
    std::vector<CandidateResult> candidates;
    const auto seedGenerationStart = Clock::now();
    const bool seedsComplete = generateCandidateSeeds(candidates, deadline, generationProgressTick);
    if (seedsComplete)
    {
        CandidateResult leastSquares;
        const auto lsStart = Clock::now();
        if (computeLeastSquaresCandidate(leastSquares, deadline))
        {
            leastSquares.constructionSeconds = std::chrono::duration<double>(Clock::now() - lsStart).count();
            LogI("C5-LS seed constructed in %.3f s", leastSquares.constructionSeconds);
            candidates.push_back(std::move(leastSquares));
        }
        else
            LogW("C5-LS seed unavailable or did not converge.");
    }
    if (candidates.empty())
    {
        LogE("Candidate generation failed; falling back to C0.");
        CandidateResult fallback;
        fallback.id = "C0";
        fallback.pitches = mInitialPitch;
        for (double& value : fallback.pitches) value = std::round(value * 10.0) / 10.0;
        candidates.push_back(fallback);
    }
    for (auto& candidate : candidates) candidate.seedPitches = candidate.pitches;
    totalGlobalPasses = candidates.size() * lambdaSchedule.size() * mollifierScaleSchedule.size();
    std::ostringstream candidateIds;
    for (size_t i = 0; i < candidates.size(); ++i)
    {
        if (i > 0) candidateIds << ", ";
        candidateIds << candidates[i].id;
    }
    LogI("Candidate generation %s: %zu candidates [%s] in %.1f s",
        seedsComplete ? "complete" : "partial", candidates.size(), candidateIds.str().c_str(),
        std::chrono::duration<double>(Clock::now() - seedGenerationStart).count());
    setProgressAtLeast(0.60);

    std::vector<unsigned char> allActive(static_cast<size_t>(mNumberOfKeys), 1);
    double recordedEntropy = 0.0;
    {
        const auto saved = mSearch.pitch;
        for (int k = 0; k < mNumberOfKeys; ++k) mSearch.pitch[static_cast<size_t>(k)] = getRecordedPitchET440(k);
        rebuildAccumulatorFor(mSearch.pitch, allActive);
        recordedEntropy = mSearch.accumulator.entropy();
        mSearch.pitch = saved;
    }
    mH_rec_moteur = recordedEntropy;
    MessageHandler::send<MessageEntropyUpdate>(mH_rec_moteur, mH_rec_moteur, 0.0, 0.0, false);

    CandidateResult* best = nullptr;
    std::string stopStatus = seedsComplete ? "completed"
        : (terminateThread() ? "cancelled" : "time_budget_during_candidate_generation");
    if (seedsOnly)
    {
        for (auto& candidate : candidates)
        {
            if (terminateThread() || Clock::now() >= deadline)
            {
                stopStatus = terminateThread() ? "cancelled" : "time_budget";
                break;
            }
            rebuildAccumulatorFor(candidate.pitches, allActive);
            candidate.entropy = candidate.initialEntropy = mSearch.accumulator.entropy();
            candidate.curvature = computeCurvaturePenalty(candidate.pitches, allActive);
            candidate.objective = computeObjective(candidate.entropy, candidate.curvature,
                selectionLambda, candidate.pitches, allActive);
            candidate.method = "Seed";
            candidate.optimizationLambda = selectionLambda;
            candidate.lambdaPasses.push_back(selectionLambda);
            candidate.mollifierScalesByPass.push_back(mollifierScale);
            candidate.entropyByPass.push_back(candidate.entropy);
            candidate.curvatureByPass.push_back(candidate.curvature);
            candidate.completed = candidate.evaluated = true;
            if (!mCommunSpectra.empty())
            {
                const auto saved = mSearch.pitch;
                mSearch.pitch = candidate.pitches;
                setAllSpectralComponentsCommun();
                candidate.commonEntropy = computeEntropyCommun();
                mSearch.pitch = saved;
            }
            if (!best || candidate.objective < best->objective) best = &candidate;
            LogI("Initial candidate %s: H=%.8f R_Break=%.6f J=%.8f",
                candidate.id.c_str(), candidate.entropy, candidate.curvature, candidate.objective);
        }
    }
    else if (compareMethods)
    {
        const auto initialCandidates = candidates;
        const bool postCompare = mParameters && mParameters->hasStringParameter("searchMode")
            && mParameters->getStringParameter("searchMode") == "postcompare";
        size_t finished = 0;
        const bool comparisonComplete = seedsComplete && runCandidateComparison(candidates,
            bankSources, mollifierScale, maxBassWidth, windowCents, maxNoGainCycles, deadline, [&]()
            {
                ++finished;
                const double baseTotal = mParameters && mParameters->hasStringParameter("searchMode")
                    && (mParameters->getStringParameter("searchMode") == "compact"
                        || mParameters->getStringParameter("searchMode") == "reduced") ? 4.0 : 112.0;
                const double lambdaCount = strongComparison ? 1.0 : allComparison ? 3.0 : 2.0;
                const double windowMethods = 5.0 * initialCandidates.size() + 2.0 * std::count_if(
                    initialCandidates.begin(), initialCandidates.end(), [](const auto& seed)
                    { return seed.id == "C1" || seed.id == "C2" || seed.id == "C3"; });
                const double postWindowCount = windowPostCompare && mParameters->getStringParameter("searchMode") == "window6post" ? 6.0 : 10.0;
                const double total = windowPostCompare ? windowMethods * postWindowCount * 2.0
                    * (scaleMode == "compare134" ? 3.0 : 1.0) * lambdaCount
                    : windowCompare ? initialCandidates.size()
                    * (mParameters->getStringParameter("searchMode") == "window20" ? 20.0 : 15.0)
                    * (scaleMode == "compare134" ? 3.0 : 1.0)
                    : (postCompare ? initialCandidates.size() * 2.0 * 3.0 : baseTotal)
                    * (windowCompare ? 1.0 : scaleMode == "compare134" ? 3.0 : 1.0)
                    * (windowCompare ? 1.0 : lambdaCount);
                setProgressAtLeast(0.60 + 0.36 * std::min(1.0, finished / total));
            });
        if (candidates.empty()) candidates = initialCandidates;
        if (!comparisonComplete)
            stopStatus = terminateThread() ? "cancelled" : "comparison_incomplete";
        for (auto& candidate : candidates)
            if (candidate.completed && (!postCompare || candidate.method == "Final")
                && (!best || candidate.objective < best->objective))
                best = &candidate;
        LogI("Candidate comparison: %zu results, status=%s, selection lambda=%.6g",
            candidates.size(), stopStatus.c_str(), selectionLambda);
    }
    else
    {
    const auto candidateStarts = std::vector<Clock::time_point>(candidates.size(), Clock::now());
    bool abortOptimization = false;
    for (size_t scaleIndex = 0; scaleIndex < mollifierScaleSchedule.size() && !abortOptimization; ++scaleIndex)
    {
        if (terminateThread()) { stopStatus = "cancelled"; break; }
        if (Clock::now() >= deadline) { stopStatus = "time_budget"; break; }
        const double currentMollifierScale = mollifierScale * mollifierScaleSchedule[scaleIndex];
        // bankSources point to the cached pre-mollifier spectra, so every
        // scale is rebuilt from the same source instead of blurring in a chain.
        if (!mSearch.bank.build(bankSources, mRecordedPitches, currentMollifierScale, maxBassWidth))
        {
            LogE("Could not rebuild KeyShiftBank for mollifier scale %.6g", currentMollifierScale);
            stopStatus = "key_shift_bank_rebuild_failed";
            break;
        }
        LogI("Mollifier scale stage %zu/%zu: scale=%.6g (relative %.6g)",
            scaleIndex + 1, mollifierScaleSchedule.size(), currentMollifierScale,
            mollifierScaleSchedule[scaleIndex]);

        for (size_t candidateIndex = 0; candidateIndex < candidates.size(); ++candidateIndex)
        {
            if (terminateThread()) { stopStatus = "cancelled"; abortOptimization = true; break; }
            if (Clock::now() >= deadline) { stopStatus = "time_budget"; abortOptimization = true; break; }
            CandidateResult& candidate = candidates[candidateIndex];
            std::vector<double> curve = candidate.pitches;
            mSearch.pitch = curve;
            updateTuningcurve(curve);
            rebuildAccumulatorFor(curve, allActive);
            double h = mSearch.accumulator.entropy();
            double r = computeCurvaturePenalty(curve, allActive);
            if (scaleIndex == 0)
                candidate.evaluated = true;
            if (scaleIndex + 1 == mollifierScaleSchedule.size())
            {
                rebuildAccumulatorFor(candidate.seedPitches, allActive);
                candidate.initialEntropy = mSearch.accumulator.entropy();
                rebuildAccumulatorFor(curve, allActive);
                h = mSearch.accumulator.entropy();
                r = computeCurvaturePenalty(curve, allActive);
            }

            candidate.completed = true;
            size_t passIndex = 0;
            // The final schedule entry is 1.0; optimizePass evaluates exact
            // 0.1-cent grid positions there, providing the final sub-cent pass.
            for (double currentLambda : lambdaSchedule)
            {
                ++passIndex;
                if (terminateThread() || Clock::now() >= deadline)
                {
                    candidate.completed = false;
                    stopStatus = terminateThread() ? "cancelled" : "time_budget";
                    abortOptimization = true;
                    break;
                }
                LogD("Candidate %s scale %.6g lambda pass %zu/%zu (lambda=%.6g) started",
                    candidate.id.c_str(), currentMollifierScale, passIndex, lambdaSchedule.size(), currentLambda);
                MessageHandler::send<MessageCaluclationProgress>(
                    MessageCaluclationProgress::CALCULATION_STATUS_UPDATED, 0.0,
                    QString("Candidat %1 (%2/%3) · échelle %4/%5 (×%6) · passe λ %7/%8 (%9)")
                        .arg(QString::fromStdString(candidate.id))
                        .arg(candidateIndex + 1)
                        .arg(candidates.size())
                        .arg(scaleIndex + 1)
                        .arg(mollifierScaleSchedule.size())
                        .arg(mollifierScaleSchedule[scaleIndex], 0, 'g', 3)
                        .arg(passIndex)
                        .arg(lambdaSchedule.size())
                        .arg(currentLambda, 0, 'g', 4));
                mSearch.sweepTraceContext = candidate.id;
                if (!optimizePass(curve, allActive, currentLambda, windowCents,
                    currentMollifierScale, maxNoGainCycles, deadline, h, r))
                {
                    candidate.completed = false;
                    stopStatus = terminateThread() ? "cancelled" : "time_budget";
                    abortOptimization = true;
                    LogW("Candidate %s scale %.6g lambda pass %zu/%zu stopped",
                        candidate.id.c_str(), currentMollifierScale, passIndex, lambdaSchedule.size());
                    break;
                }
                candidate.lambdaPasses.push_back(currentLambda);
                candidate.mollifierScalesByPass.push_back(currentMollifierScale);
                candidate.entropyByPass.push_back(h);
                candidate.curvatureByPass.push_back(r);
                ++completedGlobalPasses;
                setProgressAtLeast(0.60 + 0.36 * static_cast<double>(completedGlobalPasses)
                    / static_cast<double>(totalGlobalPasses));
                LogD("Candidate %s scale %.6g lambda pass %zu/%zu done, H=%.8f, R_Break=%.6f, J=%.8f",
                    candidate.id.c_str(), currentMollifierScale, passIndex, lambdaSchedule.size(),
                    h, r, computeObjective(h, r, currentLambda, curve, allActive));
            }
            candidate.pitches = curve;
            candidate.entropy = h;
            candidate.curvature = r;
            candidate.objective = computeObjective(h, r, lambdaSchedule.back(), curve, allActive);
            candidate.elapsedSeconds = candidate.constructionSeconds
                + std::chrono::duration<double>(Clock::now() - candidateStarts[candidateIndex]).count();
            if (abortOptimization) break;
            if (scaleIndex + 1 == mollifierScaleSchedule.size())
            {
                LogI("Candidate %s global optimization done in %.2f s: H=%.8f, R_Break=%.6f, J=%.8f",
                    candidate.id.c_str(), candidate.elapsedSeconds,
                    candidate.entropy, candidate.curvature, candidate.objective);
                if (!mCommunSpectra.empty())
                {
                    const auto savedPitch = mSearch.pitch;
                    mSearch.pitch = candidate.pitches;
                    setAllSpectralComponentsCommun();
                    candidate.commonEntropy = computeEntropyCommun();
                    mSearch.pitch = savedPitch;
                }
                if (!best || candidate.objective < best->objective) best = &candidate;
            }
        }
    }
    }

    if (!best)
    {
        // On cancellation or budget exhaustion, retain the first available seed.
        best = &candidates.front();
        best->pitches = candidates.front().pitches;
        mSearch.pitch = best->pitches;
        rebuildAccumulatorFor(mSearch.pitch, allActive);
        best->entropy = mSearch.accumulator.entropy();
        best->initialEntropy = best->entropy;
        best->curvature = computeCurvaturePenalty(mSearch.pitch, allActive);
        best->objective = computeObjective(best->entropy, best->curvature, selectionLambda, mSearch.pitch, allActive);
        best->evaluated = true;
    }
    else
    {
        mSearch.pitch = best->pitches;
    }
    if (!mSearch.bank.build(bankSources, mRecordedPitches, mollifierScale, maxBassWidth))
    {
        LogE("Could not restore the final reference mollifier scale %.6g", mollifierScale);
        return;
    }
    setAllSpectralComponents();
    updateTuningcurve(mSearch.pitch);
    const double sparseFinalEntropy = computeEntropy();
    mH_courbe_moteur = sparseFinalEntropy;
    if (mMoteurSpectraCalculate.size() == static_cast<size_t>(mNumberOfKeys))
    {
        SpectrumType denseRecorded(static_cast<size_t>(NumberOfBins), 0.0);
        SpectrumType denseCurve(static_cast<size_t>(NumberOfBins), 0.0);
        const double scale = mParameters && mParameters->hasDoubleParameter("scale")
            ? mParameters->getDoubleParameter("scale") : 1.0;
        const double maxBassWidth = mParameters && mParameters->hasDoubleParameter("maxBassWidth")
            ? mParameters->getDoubleParameter("maxBassWidth") : 50.0;
        const auto addDenseShift = [&](SpectrumType& accumulator,
            const SpectrumType& source, double shift)
        {
            int integerShift = static_cast<int>(std::floor(shift));
            double phase = shift - integerShift;
            if (phase >= 1.0 - 1e-12) { ++integerShift; phase = 0.0; }
            if (phase < 1e-12) phase = 0.0;
            const auto shifted = AuditoryPreprocessing::computeShiftedMollifiedSpectrum(
                source, integerShift, phase, scale, maxBassWidth);
            for (int bin = mLowerCutoff + 1; bin < mUpperCutoff; ++bin)
                accumulator[static_cast<size_t>(bin)] += shifted[static_cast<size_t>(bin)];
        };
        for (int k = 0; k < mNumberOfKeys; ++k)
        {
            const double et440 = 440.0 * std::pow(2.0,
                (k - mKeyNumberOfA4) / 12.0);
            const double recordedFrequency = mKeys[k].getRecordedFrequency();
            const double computedFrequency = mKeys[k].getComputedFrequency();
            const double recordedPitch = recordedFrequency > 0.0
                ? 1200.0 * std::log(recordedFrequency / et440) / MathTools::LOG2 : 0.0;
            const double computedPitch = computedFrequency > 0.0
                ? 1200.0 * std::log(computedFrequency / et440) / MathTools::LOG2 : recordedPitch;
            const auto& source = mMoteurSpectraCalculate[static_cast<size_t>(k)];
            addDenseShift(denseRecorded, source, 0.0);
            addDenseShift(denseCurve, source, computedPitch - recordedPitch);
        }
        MathTools::normalize(denseRecorded);
        MathTools::normalize(denseCurve);
        mH_rec_moteur = MathTools::computeEntropy(denseRecorded);
        mH_courbe_moteur = MathTools::computeEntropy(denseCurve);
    }
    LogI("Final H_moteur: sparse=%.8f, displayed dense=%.8f, delta=%.3e",
        sparseFinalEntropy, mH_courbe_moteur, mH_courbe_moteur - sparseFinalEntropy);
    best->entropy = mH_courbe_moteur;
    best->curvature = computeCurvaturePenalty(mSearch.pitch, allActive);
    best->objective = computeObjective(best->entropy, best->curvature, selectionLambda, mSearch.pitch, allActive);
    mH_courbe_commun = 0.0;
    if (mParameters) mParameters->setDoubleParameter("entropy", mH_courbe_moteur);
    if (mDisplayParameters) mDisplayParameters->setDoubleParameter("entropy", mH_courbe_moteur);

    const bool commonEntropyAvailable = !mCommunSpectra.empty();
    if (commonEntropyAvailable)
    {
        const auto saved = mSearch.pitch;
        for (int k = 0; k < mNumberOfKeys; ++k) mSearch.pitch[static_cast<size_t>(k)] = getRecordedPitchET440(k);
        setAllSpectralComponentsCommun();
        mH_rec_commun = computeEntropyCommun();
        mSearch.pitch = saved;
        setAllSpectralComponentsCommun();
        mH_courbe_commun = computeEntropyCommun();
        best->commonEntropy = mH_courbe_commun;
        MessageHandler::send<MessageEntropyUpdate>(mH_rec_moteur, mH_courbe_moteur,
            mH_rec_commun, mH_courbe_commun, true, false, false,
            best->curvature, true, best->objective, selectionLambda, true);
        EntropyEvaluatorManager::getInstance().setPreparedSpectra(
            std::move(mMoteurSpectra), std::move(mCommunSpectra),
            std::move(mMoteurSpectraCalculate), std::move(mCommunSpectraCalculate));
    }
    else
    {
        MessageHandler::send<MessageEntropyUpdate>(mH_rec_moteur, mH_courbe_moteur,
            0.0, 0.0, false, false, false, best->curvature, true,
            best->objective, selectionLambda, true);
    }
    setProgressAtLeast(0.98);
    writeRunLog(candidates, best->id,
        std::chrono::duration<double>(Clock::now() - runStart).count(), stopStatus,
        commonEntropyAvailable);
    std::vector<TuningCandidateSummary> candidateSummaries;
    const size_t expectedCandidatePasses = lambdaSchedule.size() * mollifierScaleSchedule.size();
    for (const auto& candidate : candidates)
    {
        if (!candidate.completed || candidate.lambdaPasses.empty()
            || (!compareMethods && candidate.lambdaPasses.size() != expectedCandidatePasses)
            || candidate.entropyByPass.size() != candidate.lambdaPasses.size()
            || candidate.curvatureByPass.size() != candidate.lambdaPasses.size()
            || candidate.pitches.size() != static_cast<size_t>(mNumberOfKeys))
            continue;
        TuningCandidateSummary summary;
        summary.id = candidate.id;
        summary.pitches = candidate.pitches;
        summary.hMoteur = candidate.entropyByPass.back();
        summary.hCommun = candidate.commonEntropy;
        summary.rBreak = candidate.curvatureByPass.back();
        summary.objective = computeObjective(summary.hMoteur, summary.rBreak, selectionLambda, candidate.pitches, allActive);
        summary.optimizationLambda = candidate.lambdaPasses.back();
        summary.selectionLambda = selectionLambda;
        summary.upperCutoffHz = Key::IndexToFrequency(mUpperCutoff);
        for (double scale : candidate.mollifierScalesByPass)
            if (summary.mollifierScales.empty() || summary.mollifierScales.back() != scale)
                summary.mollifierScales.push_back(scale);
        summary.commonEntropyAvailable = commonEntropyAvailable;
        candidateSummaries.push_back(std::move(summary));
    }
    std::stable_sort(candidateSummaries.begin(), candidateSummaries.end(),
        [](const TuningCandidateSummary& left, const TuningCandidateSummary& right)
        { return left.objective < right.objective; });
    // Keep the best-ranked representative of each near-identical curve for
    // preview. The full candidate list has already been written to the log.
    const size_t beforeFiltering = candidateSummaries.size();
    std::vector<TuningCandidateSummary> distinct;
    for (auto& candidate : candidateSummaries)
    {
        const auto duplicate = seedsOnly ? distinct.end() : std::find_if(distinct.begin(), distinct.end(),
            [&](const TuningCandidateSummary& other)
        {
            if (candidate.pitches.size() != other.pitches.size() || candidate.pitches.empty())
                return false;
            double squared = 0.0, maxDifference = 0.0;
            for (size_t k = 0; k < candidate.pitches.size(); ++k)
            {
                const double difference = std::abs(candidate.pitches[k] - other.pitches[k]);
                squared += difference * difference;
                maxDifference = std::max(maxDifference, difference);
            }
            if (std::abs(candidate.rBreak - other.rBreak) > 50.0 + 1e-9)
                return false;
            if (std::sqrt(squared / candidate.pitches.size()) <= 0.3 + 1e-9
                && maxDifference <= 1.0 + 1e-9)
                return true;

            // A4 is fixed. A nearly uniform shift of the other keys can
            // otherwise make two similarly shaped curves appear distinct.
            const size_t anchor = static_cast<size_t>(mKeyNumberOfA4);
            const size_t count = candidate.pitches.size();
            if (count < 3 || anchor >= count
                || std::abs(candidate.pitches[anchor] - other.pitches[anchor]) > 1e-9)
                return false;
            double shift = 0.0;
            for (size_t k = 0; k < count; ++k)
                if (k != anchor) shift += candidate.pitches[k] - other.pitches[k];
            shift /= static_cast<double>(count - 1);
            double residualSquared = 0.0, residualMax = 0.0;
            for (size_t k = 0; k < count; ++k)
            {
                if (k == anchor) continue;
                const double residual = candidate.pitches[k] - other.pitches[k] - shift;
                residualSquared += residual * residual;
                residualMax = std::max(residualMax, std::abs(residual));
            }
            return std::sqrt(residualSquared / static_cast<double>(count - 1)) <= 0.3 + 1e-9
                && residualMax <= 1.5 + 1e-9;
        });
        if (duplicate == distinct.end())
            distinct.push_back(candidate);
        else
        {
            candidate.similarToAnother = true;
            candidate.similarToId = duplicate->id;
        }
    }
    LogI("Candidate preview: %zu distinct curves from %zu results",
        distinct.size(), beforeFiltering);
    if (!candidateSummaries.empty())
        MessageHandler::send<MessageTuningCandidates>(candidateSummaries, best->id);
    LogI("Deterministic VNS finished: selected=%s, H=%.8f, R_Break=%.6f, J=%.8f, status=%s",
        best->id.c_str(), best->entropy, best->curvature, best->objective, stopStatus.c_str());
}

void EntropyMinimizer::writeRunLog(const std::vector<CandidateResult>& candidates,
    const std::string& selectedCandidate, double totalSeconds, const std::string& stopStatus,
    bool commonEntropyAvailable)
{
    const TraditionalCandidateConfig config;
    QJsonObject root;
    root.insert(QStringLiteral("runId"), QUuid::createUuid().toString(QUuid::WithoutBraces));
    root.insert(QStringLiteral("timestampUtc"), QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    root.insert(QStringLiteral("engine"), QStringLiteral("entropyminimizerv2"));
    root.insert(QStringLiteral("engineVersion"), QString::fromStdString(getAlgorithmVersion()));
    root.insert(QStringLiteral("logSchemaVersion"), 1);
    root.insert(QStringLiteral("selectedCandidate"), QString::fromStdString(selectedCandidate));
    root.insert(QStringLiteral("stopStatus"), QString::fromStdString(stopStatus));
    root.insert(QStringLiteral("totalSeconds"), totalSeconds);
    root.insert(QStringLiteral("keyCount"), mNumberOfKeys);
    root.insert(QStringLiteral("a4Index"), mKeyNumberOfA4);
    root.insert(QStringLiteral("communChainVersion"), EntropyEvaluator::COMMUN_CHAIN_VERSION);
    root.insert(QStringLiteral("commonEntropyAvailable"), commonEntropyAvailable);

    QJsonObject constructionConfig;
    constructionConfig.insert(QStringLiteral("partitionGridCents"), config.gridCents);
    constructionConfig.insert(QStringLiteral("c1FifthTargetBps"), config.c1FifthTarget);
    constructionConfig.insert(QStringLiteral("c1FourthTargetBps"), config.c1FourthTarget);
    constructionConfig.insert(QStringLiteral("c1PillarTargetsBps"), QJsonArray{
        config.c1OctaveTarget, config.c1F3Target, config.c1CSharp4Target, config.c1F4Target});
    constructionConfig.insert(QStringLiteral("c1BreakOrderMarginBps"), config.c1ProgressionMargin);
    constructionConfig.insert(QStringLiteral("c1BreakOrderPenaltyWeight"), config.c1ProgressionPenalty);
    constructionConfig.insert(QStringLiteral("c2FifthTargetBps"), config.c2FifthTarget);
    constructionConfig.insert(QStringLiteral("c2FourthTargetBps"), config.c2FourthTarget);
    constructionConfig.insert(QStringLiteral("c2PivotOffsetFromA4"), config.c2PivotOffset);
    constructionConfig.insert(QStringLiteral("c3FifthTargetBps"), config.c3FifthTarget);
    constructionConfig.insert(QStringLiteral("c3FourthTargetBps"), config.c3FourthTarget);
    constructionConfig.insert(QStringLiteral("octaveBatchMaxKeys"), config.octaveBatchMaxKeys);
    constructionConfig.insert(QStringLiteral("trebleOctaveTargetBps"),
        QJsonArray{config.trebleOctaveMidTarget, config.trebleOctaveHighTarget});
    constructionConfig.insert(QStringLiteral("trebleOctaveMidMaximumOffsetFromA4"), config.trebleOctaveMidMaximumOffset);
    constructionConfig.insert(QStringLiteral("bassOctaveTargetsBps"),
        QJsonArray{config.bassOctave21Target, config.bassOctave42Target, config.bassOctave63Target});
    constructionConfig.insert(QStringLiteral("trebleOctave21MinimumBps"), config.trebleOctaveMinimum);
    constructionConfig.insert(QStringLiteral("bassOctave21MinimumBps"), config.bassOctave21Minimum);
    constructionConfig.insert(QStringLiteral("bassOctave63WeightOffsetFromA4"), config.bassOctave63WeightOffset);
    constructionConfig.insert(QStringLiteral("bassOctave63WeightBelowOffset"), config.bassOctave63WeightBelowA4Minus30);
    constructionConfig.insert(QStringLiteral("octave42MaximumOffsetFromA4"), config.trebleOctave42MaximumOffset);
    constructionConfig.insert(QStringLiteral("extensionFifthBpsRange"),
        QJsonArray{config.fifthRangeMinimum, config.fifthRangeMaximum});
    constructionConfig.insert(QStringLiteral("extensionFourthBpsRange"),
        QJsonArray{config.fourthRangeMinimum, config.fourthRangeMaximum});
    constructionConfig.insert(QStringLiteral("extensionIntervalOffsetsFromA4"),
        QJsonArray{config.extensionIntervalMinimumOffset, config.extensionIntervalMaximumOffset});
    constructionConfig.insert(QStringLiteral("sixthProgressionMinimumBps"), config.sixthProgressionMinimum);
    constructionConfig.insert(QStringLiteral("sixthProgressionMaximumOffsetFromA4"), config.sixthProgressionMaximumOffset);
    constructionConfig.insert(QStringLiteral("extensionIntervalRangePenaltyWeight"), config.extensionIntervalRangePenaltyWeight);
    constructionConfig.insert(QStringLiteral("sixthProgressionPenaltyWeight"), config.sixthProgressionPenaltyWeight);
    constructionConfig.insert(QStringLiteral("toleranceReference"), QStringLiteral("piecewiseCubicC13"));
    constructionConfig.insert(QStringLiteral("toleranceAnchorOffsetsFromA4Semitones"), QJsonArray{-48, -24, 0, 24, 36});
    constructionConfig.insert(QStringLiteral("toleranceAnchorCents"), QJsonArray{30, 15, 5, 15, 30});
    root.insert(QStringLiteral("candidateConstructionConfig"), constructionConfig);

    QJsonObject parameters;
    if (mParameters)
    {
        for (const auto& pair : mParameters->getDoubleParameters())
            parameters.insert(QString::fromStdString(pair.first), pair.second);
        for (const auto& pair : mParameters->getIntParameters())
            parameters.insert(QString::fromStdString(pair.first), pair.second);
        for (const auto& pair : mParameters->getStringParameters())
            parameters.insert(QString::fromStdString(pair.first), QString::fromStdString(pair.second));
        for (const auto& pair : mParameters->getBoolParameters())
            parameters.insert(QString::fromStdString(pair.first), pair.second);
    }
    root.insert(QStringLiteral("parameters"), parameters);
    const auto extraTransitions = curvatureTransitions(0);
    root.insert(QStringLiteral("extraCurvatureBreak1"), extraTransitions.first);
    root.insert(QStringLiteral("extraCurvatureBreak2"), extraTransitions.second);
    root.insert(QStringLiteral("effectiveUpperCutoffHz"), Key::IndexToFrequency(mUpperCutoff));

    QJsonArray recorded;
    QJsonArray initial;
    QJsonArray inharmonicity;
    for (int k = 0; k < mNumberOfKeys; ++k)
    {
        recorded.append(mRecordedPitches.size() == static_cast<size_t>(mNumberOfKeys)
            ? mRecordedPitches[static_cast<size_t>(k)] : 0.0);
        initial.append(mInitialPitch[static_cast<size_t>(k)]);
        inharmonicity.append(mBForCurve.size() == static_cast<size_t>(mNumberOfKeys)
            ? mBForCurve[static_cast<size_t>(k)] : mKeys[k].getMeasuredInharmonicity());
    }
    root.insert(QStringLiteral("recordedPitchesET440"), recorded);
    root.insert(QStringLiteral("initialPitchC13"), initial);
    root.insert(QStringLiteral("inharmonicityB"), inharmonicity);

    QJsonArray candidateArray;
    for (const auto& candidate : candidates)
    {
        QJsonObject item;
        item.insert(QStringLiteral("candidateId"), QString::fromStdString(candidate.id));
        item.insert(QStringLiteral("sourceId"), QString::fromStdString(candidate.sourceId));
        item.insert(QStringLiteral("method"), QString::fromStdString(candidate.method));
        item.insert(QStringLiteral("sweepOrder"), QString::fromStdString(candidate.sweepOrder));
        if (!candidate.method.empty())
        {
            item.insert(QStringLiteral("optimizationLambda"), candidate.optimizationLambda);
            const bool strong = mParameters && mParameters->hasStringParameter("comparisonLambda")
                && mParameters->getStringParameter("comparisonLambda") == "strong";
            item.insert(QStringLiteral("objectiveReferenceLambda"), strong ? 5e-5 : 2e-5);
        }
        item.insert(QStringLiteral("evaluated"), candidate.evaluated);
        item.insert(QStringLiteral("H_initial"), candidate.evaluated
            ? QJsonValue(candidate.initialEntropy) : QJsonValue(QJsonValue::Null));
        item.insert(QStringLiteral("H_moteur"), candidate.evaluated
            ? QJsonValue(candidate.entropy) : QJsonValue(QJsonValue::Null));
        item.insert(QStringLiteral("H_commun"), commonEntropyAvailable && candidate.evaluated
            ? QJsonValue(candidate.commonEntropy) : QJsonValue(QJsonValue::Null));
        item.insert(QStringLiteral("R_Break"), candidate.evaluated
            ? QJsonValue(candidate.curvature) : QJsonValue(QJsonValue::Null));
        item.insert(QStringLiteral("bassAnchorPenalty"), candidate.evaluated
            ? QJsonValue(computeBassAnchorPenalty(candidate.pitches, std::vector<unsigned char>(static_cast<size_t>(mNumberOfKeys), 1)))
            : QJsonValue(QJsonValue::Null));
        item.insert(QStringLiteral("bassAnchorWeight"), bassAnchorWeight());
        item.insert(QStringLiteral("J_optimization"), candidate.evaluated
            ? QJsonValue(computeObjective(candidate.entropy, candidate.curvature,
                candidate.optimizationLambda, candidate.pitches,
                std::vector<unsigned char>(static_cast<size_t>(mNumberOfKeys), 1)))
            : QJsonValue(QJsonValue::Null));
        item.insert(QStringLiteral("J"), candidate.evaluated
            && (candidate.completed || candidate.id == selectedCandidate)
            ? QJsonValue(candidate.objective) : QJsonValue(QJsonValue::Null));
        item.insert(QStringLiteral("constructionSeconds"), candidate.constructionSeconds);
        item.insert(QStringLiteral("elapsedSeconds"), candidate.elapsedSeconds);
        item.insert(QStringLiteral("completed"), candidate.completed);
        QJsonArray lambdaPasses;
        QJsonArray mollifierScales;
        QJsonArray hPasses;
        QJsonArray rPasses;
        for (double value : candidate.lambdaPasses) lambdaPasses.append(value);
        for (double value : candidate.mollifierScalesByPass) mollifierScales.append(value);
        for (double value : candidate.entropyByPass) hPasses.append(value);
        for (double value : candidate.curvatureByPass) rPasses.append(value);
        item.insert(QStringLiteral("lambdaPasses"), lambdaPasses);
        item.insert(QStringLiteral("mollifierScalesByPass"), mollifierScales);
        item.insert(QStringLiteral("H_by_lambdaPass"), hPasses);
        item.insert(QStringLiteral("R_Break_by_lambdaPass"), rPasses);
        QJsonArray stages;
        for (const auto& stage : candidate.constructionStages)
        {
            QJsonObject stageItem;
            stageItem.insert(QStringLiteral("stageId"), QString::fromStdString(stage.id));
            stageItem.insert(QStringLiteral("activeKeyCount"), stage.activeKeyCount);
            stageItem.insert(QStringLiteral("H_before"), stage.entropyBefore);
            stageItem.insert(QStringLiteral("H_after"), stage.entropyAfter);
            stageItem.insert(QStringLiteral("R_Break_before"), stage.curvatureBefore);
            stageItem.insert(QStringLiteral("R_Break_after"), stage.curvatureAfter);
            stageItem.insert(QStringLiteral("elapsedSeconds"), stage.elapsedSeconds);
            stageItem.insert(QStringLiteral("completed"), stage.completed);
            QJsonArray stageLambdas;
            for (double value : stage.lambdaPasses) stageLambdas.append(value);
            stageItem.insert(QStringLiteral("lambdaPasses"), stageLambdas);
            stages.append(stageItem);
        }
        item.insert(QStringLiteral("constructionStages"), stages);
        QJsonArray sequence;
        for (int key : candidate.constructionOrder) sequence.append(key);
        item.insert(QStringLiteral("constructionOrder"), sequence);
        QJsonArray seedCurve;
        for (double value : candidate.seedPitches) seedCurve.append(value);
        item.insert(QStringLiteral("seedCurveCents"), seedCurve);
        QJsonArray curve;
        QJsonArray toleranceEdges;
        for (size_t key = 0; key < candidate.pitches.size(); ++key)
        {
            const double tolerance = getTolerance(static_cast<int>(key));
            const double deviation = candidate.pitches[key] - mInitialPitch[key];
            const double distanceToEdge = tolerance - std::abs(deviation);
            if (distanceToEdge <= 0.1000001)
            {
                QJsonObject edge;
                edge.insert(QStringLiteral("keyIndex"), static_cast<int>(key));
                edge.insert(QStringLiteral("deviationCents"), deviation);
                edge.insert(QStringLiteral("toleranceCents"), tolerance);
                edge.insert(QStringLiteral("distanceToNearestEdgeCents"), distanceToEdge);
                toleranceEdges.append(edge);
            }
        }
        for (double value : candidate.pitches) curve.append(value);
        item.insert(QStringLiteral("toleranceEdgeKeys"), toleranceEdges);
        item.insert(QStringLiteral("toleranceEdgeCount"), static_cast<int>(toleranceEdges.size()));
        item.insert(QStringLiteral("finalCurveCents"), curve);
        candidateArray.append(item);
    }
    root.insert(QStringLiteral("candidates"), candidateArray);
    if (!mSearch.sweepTrace.empty())
    {
        QJsonArray sweeps;
        for (const auto& trace : mSearch.sweepTrace)
        {
            QJsonObject entry;
            entry.insert(QStringLiteral("candidate"), QString::fromStdString(trace.context));
            entry.insert(QStringLiteral("lambda"), trace.lambda);
            entry.insert(QStringLiteral("scale"), trace.scale);
            entry.insert(QStringLiteral("radiusCents"), trace.radius);
            entry.insert(QStringLiteral("maxMoveCents"), trace.maxMove);
            entry.insert(QStringLiteral("keyIndex"), trace.key);
            entry.insert(QStringLiteral("fromCents"), trace.from);
            entry.insert(QStringLiteral("toCents"), trace.to);
            entry.insert(QStringLiteral("H"), trace.h);
            entry.insert(QStringLiteral("R_Break"), trace.r);
            sweeps.append(entry);
        }
        root.insert(QStringLiteral("coordinateSweeps"), sweeps);
    }

    const bool bassDiagnostic = mParameters && mParameters->hasStringParameter("searchMode")
        && mParameters->getStringParameter("searchMode") == "bassdiagnostic";
    if (bassDiagnostic && stopStatus == "completed" && mNumberOfKeys > 12
        && mSearch.pitch.size() == static_cast<size_t>(mNumberOfKeys)
        && mRecordedPitches.size() == mSearch.pitch.size()
        && mSearch.bank.numberOfKeys() == mNumberOfKeys)
    {
        const double configuredLambda = mParameters->hasDoubleParameter("lambda")
            ? mParameters->getDoubleParameter("lambda") : 2e-5;
        const double lambda = std::isfinite(configuredLambda) && configuredLambda >= 0.0
            ? configuredLambda : 2e-5;
        const std::vector<unsigned char> active(static_cast<size_t>(mNumberOfKeys), 1);
        IncrementalEntropyAccumulator base;
        base.initialize(NumberOfBins, mLowerCutoff, mUpperCutoff);
        (void)base.rebuild(mSearch.bank, mSearch.pitch, mRecordedPitches);
        const double baseH = base.entropy();
        const double baseR = computeCurvaturePenalty(mSearch.pitch, active);
        // Remove the first octave once. Each trial adds its own 12 spectra.
        for (int k = 0; k < 12; ++k)
        {
            int shift = 0;
            const auto& spectrum = mSearch.bank.spectrumForPitch(k, mSearch.pitch[static_cast<size_t>(k)],
                mRecordedPitches[static_cast<size_t>(k)], shift);
            base.remove(spectrum, shift);
        }
        QJsonObject diagnostic;
        diagnostic.insert(QStringLiteral("lambda"), lambda);
        diagnostic.insert(QStringLiteral("upperCutoffHz"), Key::IndexToFrequency(mUpperCutoff));
        diagnostic.insert(QStringLiteral("baseH"), baseH);
        diagnostic.insert(QStringLiteral("baseR"), baseR);
        const double baseJ = computeObjective(baseH, baseR, lambda, mSearch.pitch, active);
        diagnostic.insert(QStringLiteral("baseJ"), baseJ);
        QJsonArray trials;
        QJsonObject bestTrial;
        double bestJ = std::numeric_limits<double>::infinity();
        for (int liftStep = -12; liftStep <= 12 && !terminateThread(); ++liftStep)
        for (int bowStep = -4; bowStep <= 4 && !terminateThread(); ++bowStep)
        {
            const double lift = 2.5 * liftStep;
            const double bow = 2.5 * bowStep;
            std::vector<double> curve = mSearch.pitch;
            QJsonArray pitches, margins;
            bool withinTolerance = true;
            IncrementalEntropyAccumulator trial = base;
            for (int k = 0; k < 12; ++k)
            {
                const size_t index = static_cast<size_t>(k);
                const double t = static_cast<double>(k) / 12.0;
                if (liftStep != 0 || bowStep != 0)
                    curve[index] = std::round(10.0 * (mSearch.pitch[index] + lift * (1.0 - t)
                        + bow * std::sin(3.14159265358979323846 * t))) / 10.0;
                const double margin = getTolerance(k) - std::abs(curve[index] - mInitialPitch[index]);
                if (margin < -1e-9) withinTolerance = false;
                pitches.append(curve[index]);
                margins.append(margin);
                int shift = 0;
                const auto& spectrum = mSearch.bank.spectrumForPitch(k, curve[index],
                    mRecordedPitches[index], shift);
                trial.add(spectrum, shift);
            }
            const double h = trial.entropy();
            const double r = computeCurvaturePenalty(curve, active);
            const double objective = computeObjective(h, r, lambda, curve, active);
            QJsonObject point;
            point.insert(QStringLiteral("liftAtA0Cents"), lift);
            point.insert(QStringLiteral("bowCents"), bow);
            point.insert(QStringLiteral("withinTolerance"), withinTolerance);
            point.insert(QStringLiteral("bassPitchesCents"), pitches);
            point.insert(QStringLiteral("marginToBoundsCents"), margins);
            point.insert(QStringLiteral("H"), h);
            point.insert(QStringLiteral("R"), r);
            point.insert(QStringLiteral("J"), objective);
            point.insert(QStringLiteral("deltaJ"), objective - baseJ);
            trials.append(point);
            if (withinTolerance && objective < bestJ) { bestJ = objective; bestTrial = point; }
        }
        diagnostic.insert(QStringLiteral("trials"), trials);
        diagnostic.insert(QStringLiteral("bestWithinTolerance"), bestTrial);
        root.insert(QStringLiteral("bassDiagnostic"), diagnostic);
        LogI("Bass diagnostic: %d trials, base J=%.8f, best in tolerance J=%.8f",
            static_cast<int>(trials.size()), baseJ, bestJ);
    }

    const bool diagnosticOnly = mParameters && mParameters->hasStringParameter("searchMode")
        && mParameters->getStringParameter("searchMode") == "cutoffdiagnostic";
    if (mParameters && (diagnosticOnly || (mParameters->hasStringParameter("cutoffDiagnostic")
        && mParameters->getStringParameter("cutoffDiagnostic") == "on"))
        && stopStatus == "completed" && mNumberOfKeys > 0
        && mSearch.pitch.size() == static_cast<size_t>(mNumberOfKeys)
        && mRecordedPitches.size() == mSearch.pitch.size()
        && mSearch.bank.numberOfKeys() == mNumberOfKeys)
    {
        // Use the restored reference-scale bank. All cutoffs see the same
        // pitches and spectra. No optimization or live accumulator is changed.
        const double autoHz = mPiano.getEqualTempFrequency(mNumberOfKeys - 1, 0, 440) * 1.13;
        const int autoBin = EntropyEvaluator::motorUpperCutoff(autoHz, 0.0);
        QJsonObject diagnostic;
        diagnostic.insert(QStringLiteral("candidateId"), QString::fromStdString(selectedCandidate));
        diagnostic.insert(QStringLiteral("automaticCutoffHz"), Key::IndexToFrequency(autoBin));
        diagnostic.insert(QStringLiteral("mollifierScale"), mParameters->getDoubleParameter("scale"));
        QJsonArray bands;
        for (double requestedHz : {0.0, 5000.0, 6000.0, 8000.0, 10000.0})
        {
            const int cutoff = EntropyEvaluator::motorUpperCutoff(autoHz, requestedHz);
            IncrementalEntropyAccumulator accumulator;
            accumulator.initialize(NumberOfBins, mLowerCutoff, cutoff);
            QJsonArray keyEnergy;
            double addedTotal = 0.0;
            for (int k = 0; k < mNumberOfKeys; ++k)
            {
                const size_t index = static_cast<size_t>(k);
                int shift = 0;
                const auto& spectrum = mSearch.bank.spectrumForPitch(k, mSearch.pitch[index],
                    mRecordedPitches[index], shift);
                double energy = 0.0, added = 0.0, peak = 0.0;
                int peakBin = -1;
                for (size_t i = 0; i < spectrum.bins.size(); ++i)
                {
                    const int bin = spectrum.bins[i] + shift;
                    if (bin <= mLowerCutoff || bin >= cutoff) continue;
                    const double value = spectrum.values[i];
                    energy += value;
                    if (bin >= autoBin)
                    {
                        added += value;
                        if (value > peak) { peak = value; peakBin = bin; }
                    }
                }
                addedTotal += added;
                accumulator.add(spectrum, shift);
                QJsonObject key;
                key.insert(QStringLiteral("keyIndex"), k);
                key.insert(QStringLiteral("includedEnergy"), energy);
                key.insert(QStringLiteral("energyAboveAutoCutoff"), added);
                if (peakBin >= 0)
                {
                    const double peakHz = Key::IndexToFrequency(peakBin);
                    const double fundamental = mPiano.getEqualTempFrequency(k, 0, 440)
                        * std::pow(2.0, mSearch.pitch[index] / 1200.0);
                    key.insert(QStringLiteral("addedPeakHz"), peakHz);
                    key.insert(QStringLiteral("addedPeakValue"), peak);
                    key.insert(QStringLiteral("approxHarmonic"), fundamental > 0.0
                        ? peakHz / fundamental : 0.0);
                }
                keyEnergy.append(key);
            }
            const double referenceH = accumulator.entropy();
            const double total = accumulator.total();
            const int last = mNumberOfKeys - 1;
            const size_t lastIndex = static_cast<size_t>(last);
            int oldShift = 0;
            const auto& oldSpectrum = mSearch.bank.spectrumForPitch(last, mSearch.pitch[lastIndex],
                mRecordedPitches[lastIndex], oldShift);
            accumulator.remove(oldSpectrum, oldShift);
            QJsonArray scan;
            for (int offset = -10; offset <= 10; ++offset)
            {
                const double pitch = mSearch.pitch[lastIndex] + offset;
                int shift = 0;
                const auto& spectrum = mSearch.bank.spectrumForPitch(last, pitch,
                    mRecordedPitches[lastIndex], shift);
                const double h = accumulator.evaluateAddition(spectrum, shift);
                QJsonObject point;
                point.insert(QStringLiteral("offsetCents"), offset);
                point.insert(QStringLiteral("H"), h);
                point.insert(QStringLiteral("deltaH"), h - referenceH);
                point.insert(QStringLiteral("withinTolerance"),
                    std::abs(pitch - mInitialPitch[lastIndex]) <= getTolerance(last) + 1e-9);
                scan.append(point);
            }
            QJsonObject band;
            band.insert(QStringLiteral("requestedCutoffHz"), requestedHz);
            band.insert(QStringLiteral("effectiveCutoffHz"), Key::IndexToFrequency(cutoff));
            band.insert(QStringLiteral("H"), referenceH);
            band.insert(QStringLiteral("totalEnergy"), total);
            band.insert(QStringLiteral("fractionAboveAutoCutoff"), total > 0.0 ? addedTotal / total : 0.0);
            band.insert(QStringLiteral("energyByKey"), keyEnergy);
            band.insert(QStringLiteral("lastKeyIndex"), last);
            band.insert(QStringLiteral("lastKeyScan"), scan);
            bands.append(band);
            LogI("Cutoff diagnostic %.1f Hz: H=%.8f, energy above auto=%.3f%%",
                Key::IndexToFrequency(cutoff), referenceH, total > 0.0 ? 100.0 * addedTotal / total : 0.0);
        }
        diagnostic.insert(QStringLiteral("bands"), bands);
        root.insert(QStringLiteral("cutoffDiagnostic"), diagnostic);
    }

    const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    const QString directory = QDir(appData).filePath(QStringLiteral("entropyminimizerv2/logs"));
    if (!QDir().mkpath(directory))
    {
        LogW("Could not create entropyminimizerv2 log directory: %s", directory.toLocal8Bit().constData());
        return;
    }
    const QString fileName = QDir(directory).filePath(
        QStringLiteral("entropy-v2-%1.json").arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
    QFile file(fileName);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        LogW("Could not write entropyminimizerv2 run log: %s", fileName.toLocal8Bit().constData());
        return;
    }
    const QByteArray json = QJsonDocument(root).toJson(QJsonDocument::Indented);
    if (file.write(json) != json.size())
    {
        LogW("Incomplete entropyminimizerv2 run log: %s", fileName.toLocal8Bit().constData());
    }
    else
    {
        LogI("Entropy minimizer run log: %s", fileName.toLocal8Bit().constData());
    }
}

void EntropyMinimizer::minimizeEntropy ()
{
    int cents=200; // tenths of a cent; retains the legacy +/-10-cent proposal width

    // Create random device for probabilistic seeding:
    std::random_device rd;
    int user_seed = mParameters->getIntParameter("seed");
    // Initialze Mersenne twister with random seed:
    // - if user_seed=0 use rd
    // - else use the seed of the user
    std::mt19937 generator((user_seed == 0) ? rd() : user_seed);

    // Define distributions to be used:
    std::binomial_distribution<int> binomial(cents);
    std::uniform_int_distribution<int> keydist(0,mNumberOfKeys-1);
    std::uniform_real_distribution<double> probdist(0,1);

    // copy initial condition to the actual pitch
    for (int k=0; k<mNumberOfKeys; k++)
        mSearch.pitch[k] = std::round(mInitialPitch[k] * 10.0) / 10.0;
    updateTuningcurve();

    setAllSpectralComponents();

    // ===== DIAGNOSTIC TEMPORAIRE : état avant Monte-Carlo =====
    #if CONFIG_ENABLE_XMGRACE
        for (int k = 60; k < mNumberOfKeys; ++k)
            LogI("DIAG BeforeMC: key=%d mSearch.pitch=%.1f mInitialPitch=%.3f",
                k, mSearch.pitch[k], mInitialPitch[k]);
    #endif
    // =========================================================
    

    // H_rec moteur est invariant pendant l'optimisation : on le calcule une
    // seule fois avant la boucle. H_commun sera calculé à la fin.
        {
            std::vector<double> savePitch(mSearch.pitch);
            for (int k = 0; k < mNumberOfKeys; ++k)
                mSearch.pitch[k] = getRecordedPitchET440(k);
            setAllSpectralComponents();
            mH_rec_moteur = computeEntropy();
            mSearch.pitch = savePitch;
            setAllSpectralComponents();
        }
    LogI("H_rec_moteur = %f", mH_rec_moteur);


    // V2 (2.4): envoyer l'état initial (H_rec, H_courbe = H_rec).
    MessageHandler::send<MessageEntropyUpdate>(
        mH_rec_moteur, mH_rec_moteur,
        0.0, 0.0, false);

    // compute initial entropy
    double H = computeEntropy();
    LogI("STARTING WITH ENTROPY H=%lf.",H);

    // counter for calculating progress
    uint64_t attemptsCounter = 0;
    uint64_t updatesSinceLastChange = 0;

    // helper function for accepting an update and handling the progress bar
    auto acceptUpdate = [&H,&attemptsCounter,&updatesSinceLastChange,this] (int keynumber, double Hnew)
    {
        // update entropy and tuning curve
        H = Hnew;
        LogI("ENTROPY H=%lf.",H);

        // H_commun est un indicateur de comparaison : il est différé à la fin
        // de l'optimisation et ne participe jamais à l'acceptation des essais.
        mH_courbe_moteur = H;

        // Signale à l'UI que H_commun sera disponible au terme du calcul.
        MessageHandler::send<MessageEntropyUpdate>(
            mH_rec_moteur, mH_courbe_moteur,
            0.0, 0.0, false);


        if (keynumber>=0) updateTuningcurve(keynumber);
        else updateTuningcurve();

        // update entropy parameter
        mParameters->setDoubleParameter("entropy", H);
        if (mDisplayParameters) mDisplayParameters->setDoubleParameter("entropy", H);

        // 'reset' updates
        updatesSinceLastChange /= 2;

        //output for testing
        //writeAccumulator("0-accumulator.dat");
        //writeSpectrum(4,"tuned",mSearch.pitch[4]-getRecordedPitchET440(4));
        //writeSpectrum(16,"tuned",mSearch.pitch[16]-getRecordedPitchET440(16));
        //writeSpectrum(28,"tuned",mSearch.pitch[28]-getRecordedPitchET440(28));
    };

    double methodRatio = 1;
    double lastProgress = 0;
    double pbAcc = 0;
    double pbVel = 0;

    // accuracy (duration) of algorithm
    int stepsToFinish = 100;
    std::string accuracy = mParameters->getStringParameter("accuracy");
    if (accuracy == "low") {stepsToFinish = 50;}
    else if (accuracy == "standard") {stepsToFinish = 100;}
    else if (accuracy == "high") {stepsToFinish = 150;}
    else if (accuracy == "infinite") {stepsToFinish = -1;}
    else {LogE("Accuracy %s is not supported, using standard.", accuracy.c_str());}


    LogV("Accuracy is %s, using %d as max steps.", accuracy.c_str(), stepsToFinish);

    // if infinite reset calculation progress
    if (stepsToFinish < 0) showCalculationProgress(0);

    // Main thread loop in which the computation is carried out
    while (not terminateThread())
    {
        ++attemptsCounter;
        ++updatesSinceLastChange;

        // update progress
        if (stepsToFinish > 0)
        {
            double progress = static_cast<double>(updatesSinceLastChange) / stepsToFinish;
            progress = std::max(progress, lastProgress);
            pbAcc = std::max(-1.0, std::min(1.0, (progress - lastProgress)));
            pbVel += pbAcc * 1.0;
            pbVel = std::max(0.0, pbVel);
            progress = pbVel * 0.001;
            lastProgress = progress;
            showCalculationProgress (progress);
            if (attemptsCounter % 100 == 0) {
                LogV("Progress: %f", progress);
            }

            // if progress larger than 1 stop the calculation
            if (progress > 1) break;
        }

        // If external manual change of tuning curve reset entropy
        bool recalculateEntropy = false;
        int recalculateKey = -1;
        double recalculateFrequency = 0.0;
        {
            std::lock_guard<std::mutex> lock(mManualChangeMutex);
            if (mRecalculateEntropy) {
                recalculateEntropy = true;
                recalculateKey = mRecalculateKey;
                recalculateFrequency = mRecalculateFrequency;
                mRecalculateEntropy = false;
                mRecalculateKey = -1;
                mRecalculateFrequency = 0.0;
            }
        }
        if (recalculateEntropy)
        {
            double manualpitch = getPitchET440(recalculateKey,recalculateFrequency);
            LogI("NEW PITCH(%d) = %.3f.",recalculateKey,manualpitch);
            modifySpectralComponent(recalculateKey,manualpitch);
            H = computeEntropy();
            LogI("RESET ENTROPY H = %lf.",H);
        }

        // ********************************************************************
        // ************** Core of the whole entropy piano tuner: **************
        // ********************************************************************

        // Select a random key which is different from A4
        int keynumber;
        do keynumber = keydist(generator); while (keynumber==mKeyNumberOfA4);


        if (probdist(generator)>methodRatio)
        // (a) Monte-Carlo step by changing the pitch of an individual key
        {
            double oldpitch = mSearch.pitch[keynumber];
            double initialpitch =  mInitialPitch[keynumber];
            double tolerance = getTolerance(keynumber);
            double newpitch;
            do newpitch = std::round((oldpitch + (binomial(generator)-cents/2) / 10.0) * 10.0) / 10.0;
            while (((fabs(oldpitch-initialpitch) < tolerance and
                     fabs(newpitch-initialpitch) > tolerance)
                     or newpitch == oldpitch)
                    and not terminateThread());

            int oldShift = 0;
            const auto& oldSpectrum = mSearch.bank.spectrumForPitch(keynumber, oldpitch,
                mRecordedPitches[static_cast<size_t>(keynumber)], oldShift);
            mSearch.accumulator.remove(oldSpectrum, oldShift);

            int newShift = 0;
            const auto& newSpectrum = mSearch.bank.spectrumForPitch(keynumber, newpitch,
                mRecordedPitches[static_cast<size_t>(keynumber)], newShift);
            const double Hnew = mSearch.accumulator.evaluateAddition(newSpectrum, newShift);
            // Evaluate in read-only mode; only the winner is committed.
            if (Hnew < H)
            {
                mSearch.accumulator.add(newSpectrum, newShift);
                mSearch.pitch[keynumber] = newpitch;
                acceptUpdate(keynumber, Hnew);
            }
            else
            {
                // A non-grid old pitch and candidate share the scratch slot.
                // Recreate the old sparse response before restoring it.
                int restoreShift = 0;
                const auto& restoreSpectrum = mSearch.bank.spectrumForPitch(
                    keynumber, oldpitch, mRecordedPitches[static_cast<size_t>(keynumber)], restoreShift);
                mSearch.accumulator.add(restoreSpectrum, restoreShift);
            }
        }


        else
        // (b) perform a Monte Carlo trial in which a whole section is moved by +/- 1.
        {
            std::vector<double> savePitch(mSearch.pitch);
            int sign = (probdist(generator)<0.5 ? 1:-1);
            if (keynumber < mKeyNumberOfA4)
            {
                for (int k=0; k<=keynumber; ++k) mSearch.pitch[k]+=sign;
            }
            else
            {
                for (int k=keynumber; k<mNumberOfKeys; ++k) mSearch.pitch[k]+=sign;
            }
            setAllSpectralComponents();


            double Hnew = computeEntropy();
            // If new entropy is lower accept the update, otherwise restore old situation
            if (Hnew < H)
            {
                acceptUpdate (-1,Hnew);
                methodRatio *= 0.995;
            }
            else
            {
                mSearch.pitch = savePitch;
                setAllSpectralComponents();
            }
        }

        // A complete key sweep is the numerical checkpoint for the
        // differential accumulator. Rebuild from the committed curve and
        // report the maximum bin error before replacing the old state.
        if (attemptsCounter % static_cast<uint64_t>(mNumberOfKeys) == 0)
        {
            const auto drift = mSearch.accumulator.rebuild(
                mSearch.bank, mSearch.pitch, mRecordedPitches);
            if (drift.relativeTAvailable)
            {
                LogD("IncrementalEntropyAccumulator drift: bins=%.3e, dT=%.3e, relT=%.3e after %llu attempts",
                    drift.maxBinError, drift.absoluteTError, drift.relativeTError,
                    static_cast<unsigned long long>(attemptsCounter));
            }
            else
            {
                LogD("IncrementalEntropyAccumulator drift: bins=%.3e, dT_abs=%.3e, relT unavailable after %llu attempts",
                    drift.maxBinError, drift.absoluteTError,
                    static_cast<unsigned long long>(attemptsCounter));
            }
            if (drift.maxBinError > 1e-9
                || (drift.relativeTAvailable && drift.relativeTError > 1e-9)
                || (!drift.relativeTAvailable && drift.absoluteTError > 1e-9))
                LogW("IncrementalEntropyAccumulator drift exceeds 1e-9");
            H = computeEntropy();
        }
    }

    // H_commun est calculé une seule fois, après la fin de la boucle. Il
    // utilise tous les bins, conformément au référentiel commun (sans les
    // coupures propres à l'accumulateur moteur).
    if (!mCommunSpectra.empty())
    {
        std::vector<double> savePitch(mSearch.pitch);
        for (int k = 0; k < mNumberOfKeys; ++k)
            mSearch.pitch[k] = getRecordedPitchET440(k);
        setAllSpectralComponentsCommun();
        mH_rec_commun = computeEntropyCommun();

        mSearch.pitch = savePitch;
        setAllSpectralComponentsCommun();
        mH_courbe_commun = computeEntropyCommun();

        MessageHandler::send<MessageEntropyUpdate>(
            mH_rec_moteur, H,
            mH_rec_commun, mH_courbe_commun, true);
        LogI("H_commun final: H_rec=%f, H_courbe=%f",
            mH_rec_commun, mH_courbe_commun);

        // Le bouton Évaluer réutilisera exactement les spectres de cette
        // optimisation au lieu de les recalculer depuis le Piano source.
        EntropyEvaluatorManager::getInstance().setPreparedSpectra(
            std::move(mMoteurSpectra), std::move(mCommunSpectra),
            std::move(mMoteurSpectraCalculate), std::move(mCommunSpectraCalculate));
    }

    // ===== DIAGNOSTIC TEMPORAIRE : état après Monte-Carlo =====
    // for (int k = 60; k < mNumberOfKeys; ++k)
    //    LogI("DIAG AfterMC: key=%d mSearch.pitch=%.1f mInitialPitch=%.3f",
    //        k, mSearch.pitch[k], mInitialPitch[k]);
    // ========================================================

#if CONFIG_ENABLE_XMGRACE
    for (int k=0; k < mNumberOfKeys; ++k) writeSpectrum(k,"middle",mSearch.pitch[k]-getRecordedPitchET440(k));
#endif // CONFIG_ENABLE_XMGRACE

}



//-----------------------------------------------------------------------------
//                  compute recorded pitch against ET 440
//-----------------------------------------------------------------------------

///////////////////////////////////////////////////////////////////////////////
/// Compute the pitch versus equal temperament 440 in cents.
/// \return Pitch in cents
///////////////////////////////////////////////////////////////////////////////

double EntropyMinimizer::getRecordedPitchET440(int keynumber)
{
    double ET440 = 440.0 * pow(2,1.0/12.0*(keynumber-mKeyNumberOfA4));
    double frec = mKeys[keynumber].getRecordedFrequency();
    return 1200*log(frec/ET440)/MathTools::LOG2;
}

//-----------------------------------------------------------------------------
//                     get computed pitch against ET 440
//-----------------------------------------------------------------------------

///////////////////////////////////////////////////////////////////////////////
/// Get the computed pitch versus equal temperament 440 in cents.
/// \param f : frequency
/// \return Pitch in cents
///////////////////////////////////////////////////////////////////////////////

double EntropyMinimizer::getPitchET440(int keynumber, double f)
{
    double ET440 = 440.0 * pow(2,1.0/12.0*(keynumber-mKeyNumberOfA4));
    return 1200*log(f/ET440)/MathTools::LOG2;
}



//-----------------------------------------------------------------------------
//			Write function for development purposes
//-----------------------------------------------------------------------------

void EntropyMinimizer::writeAccumulator(std::string filename)
{
#if CONFIG_ENABLE_XMGRACE
    std::ofstream os (filename);
    for (int m=0; m<NumberOfBins; ++m)
    {
        os << Key::IndexToFrequency(m) << "\t" << mSearch.accumulator.values()[m] << std::endl;
    }
    os.close();
#else
    (void)filename; // suppress warnings
#endif // CONFIG_ENABLE_XMGRACE
}

//-----------------------------------------------------------------------------
//			Write function for development purposes
//-----------------------------------------------------------------------------

void EntropyMinimizer::writeSpectrum (int k,std::string filename, int pitch)
{
#if CONFIG_ENABLE_XMGRACE
    std::stringstream ss;
    ss << "spectrum/" << k << "-"<< filename << ".dat";
    std::ofstream os(ss.str());
    auto v = mPiano.getKey(k).getSpectrum();
    os << "# pitch= " << pitch << std::endl;
    for (uint m=abs(pitch); m<v.size()-abs(pitch); ++m)
    {
        if (v.size() != static_cast<size_t>(NumberOfBins)) os << m+pitch << "\t" << v[m] << std::endl;
        else os << Key::IndexToFrequency(m+pitch) << "\t" << v[m] << std::endl;
    }
    os.close();
#else
    (void)filename; (void)k; (void)pitch; // suppress warnings
#endif // CONFIG_ENABLE_XMGRACE
}

ALGORITHM_CPP_END
