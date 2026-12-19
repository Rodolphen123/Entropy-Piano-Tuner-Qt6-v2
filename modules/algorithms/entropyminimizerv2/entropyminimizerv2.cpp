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
#include "entropyevaluatormanager.h"

#include <random>
#include <iostream>
#include <algorithm>
#include <sstream>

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
    mPitch(mNumberOfKeys),
    mInitialPitch(mNumberOfKeys),
    mRecalculateEntropy(false),
    mRecalculateKey(-1),
    mAccumulatorCommun(NumberOfBins),
    mRecalculateFrequency(0)

{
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
    // show initially a horizontal tuning curve
    for (int k=0; k<mNumberOfKeys; k++)
    {
        double f = mPiano.getEqualTempFrequency(k,0,440);
        mKeyboard[k].setComputedFrequency(f);
        updateTuningCurve(k, f);
    }

    bool success = performAuditoryPreprocessing();

    if (success)
    {
        LogI("Compute initial condition");
        ComputeInitialTuningCurve();

        msleep(500);

        MessageHandler::send<MessageCaluclationProgress>
                (MessageCaluclationProgress::CALCULATION_ENTROPY_REDUCTION_STARTED);

        LogI("Start entropy minimization");
        minimizeEntropy();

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
                writeSpectrum(keynumber,"modified",mPitch[keynumber]-getRecordedPitchET440(keynumber));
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
        evalParams.inharmonicityPolicy = AP.getInharmonicityPolicy();
        evalParams.breakKeyIndex = mParameters->hasIntParameter("breakKeyIndex")
            ? mParameters->getIntParameter("breakKeyIndex") : 0;
        evalParams.mollifierScale = mParameters->getDoubleParameter("scale");
        evalParams.maxBassWidth = mParameters->getDoubleParameter("maxBassWidth");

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
    if (!mKeyShiftBank.build(bankSources, mRecordedPitches, mollifierScale, maxBassWidth))
    {
        LogW("EntropyMinimizerV2: impossible de construire KeyShiftBank");
        return false;
    }
    mEntropyAccumulator.initialize(NumberOfBins, mLowerCutoff, mUpperCutoff);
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
/// This function translates the actual mPitch value into the corresponding
/// frequency, stores the value in the local piano copy mPiano and sends a
/// message that the tuning curve has to be redrawn.
/// \param keynumber : Number of the key to be updated
///////////////////////////////////////////////////////////////////////////////

void EntropyMinimizer::updateTuningcurve (int keynumber)
{
    EptAssert (keynumber>=0 and keynumber<mNumberOfKeys,"Range of keynumber");
    double f = mPiano.getDefiningTempFrequency(keynumber, mPitch[keynumber],440);
    updateTuningCurve(keynumber, f);
}


///////////////////////////////////////////////////////////////////////////////
/// \brief Update the entire tuning curve
///
/// This function translates the all mPitch values into the corresponding
/// frequencies, stores the values in the local piano copy mPiano and sends a
/// sequence of messages that the tuning curve has to be redrawn.
///////////////////////////////////////////////////////////////////////////////

void EntropyMinimizer::updateTuningcurve ()
{
    for (int keynumber = 0; keynumber < mNumberOfKeys; ++keynumber)
        updateTuningcurve(keynumber);
}


//-----------------------------------------------------------------------------
//       Clear the accumulator as well as the intensities and pitches
//-----------------------------------------------------------------------------

void EntropyMinimizer:: clear()
{
    mEntropyAccumulator.initialize(NumberOfBins, mLowerCutoff, mUpperCutoff);
    mPitch.assign(mNumberOfKeys,0);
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
    const auto& sparse = mKeyShiftBank.spectrumForPitch(keynumber, pitch,
        mRecordedPitches[static_cast<size_t>(keynumber)], q);
    mEntropyAccumulator.add(sparse, q, intensity);
}


//-----------------------------------------------------------------------------
//     Modify a spectral component in the accumulator, keeping the norm
//-----------------------------------------------------------------------------

void EntropyMinimizer::modifySpectralComponent (int keynumber,
                                                double pitch)
{
    EptAssert(keynumber>=0 and keynumber<mNumberOfKeys,"Range of parameter key");

    addToAccumulator(keynumber, mPitch[keynumber], -1.0);
    addToAccumulator(keynumber, pitch, 1.0);
    mPitch[keynumber] = pitch;
}


//-----------------------------------------------------------------------------
//                          Set all spectral components
//-----------------------------------------------------------------------------

void EntropyMinimizer::setAllSpectralComponents ()
{
    (void)mEntropyAccumulator.rebuild(mKeyShiftBank, mPitch, mRecordedPitches);
}

//-----------------------------------------------------------------------------
//          V2 (2.4): setAllSpectralComponents pour H_commun
//-----------------------------------------------------------------------------

void EntropyMinimizer::setAllSpectralComponentsCommun()
{
    mAccumulatorCommun.assign(NumberOfBins, 0);
    for (int k = 0; k < mNumberOfKeys; ++k)
    {
        const double delta = mPitch[k] - getRecordedPitchET440(k);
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

void EntropyMinimizer::ComputeInitialTuningCurve ()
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
    auto setValue = [this,&progress](int k, double value)
    {
        msleep(20);
        mInitialPitch[k] = value;
        mPitch[k] = std::round(value * 10.0) / 10.0;
        updateTuningcurve(k);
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
    for (int k=numberA3-1; k>=0; k--)
    {
        double pitch63 = mInitialPitch[k+12] + cents(k+12,3) -cents(k,6);
        double pitch105 = mInitialPitch[k+12] + cents(k+12,5) -cents(k,10);
        double fraction = 1.0*k/numberA3;
        setValue(k,pitch63*fraction+pitch105*(1-fraction));
    }

    // ===== DIAGNOSTIC TEMPORAIRE : chaîne d'extension à droite =====
    #if CONFIG_ENABLE_XMGRACE
        for (int k = 60; k < mNumberOfKeys; ++k)
        {
            const double Bk = mKeys[k].getMeasuredInharmonicity();
            LogI("DIAG ComputeInitial: key=%d B=%.6e cents2=%.3f cents4=%.3f "
                "mInitialPitch=%.3f mPitch=%.1f tolerance=%.3f",
                k, Bk, cents(k, 2), cents(k, 4),
                mInitialPitch[k], mPitch[k], getTolerance(k));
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
    return dkey<0 ? f(a1,b1,dkey) : f(a2,b2,dkey);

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
    return mEntropyAccumulator.entropy();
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
        mPitch[k] = std::round(mInitialPitch[k] * 10.0) / 10.0;
    updateTuningcurve();

    setAllSpectralComponents();

    // ===== DIAGNOSTIC TEMPORAIRE : état avant Monte-Carlo =====
    #if CONFIG_ENABLE_XMGRACE
        for (int k = 60; k < mNumberOfKeys; ++k)
            LogI("DIAG BeforeMC: key=%d mPitch=%.1f mInitialPitch=%.3f",
                k, mPitch[k], mInitialPitch[k]);
    #endif
    // =========================================================
    

    // H_rec moteur est invariant pendant l'optimisation : on le calcule une
    // seule fois avant la boucle. H_commun sera calculé à la fin.
        {
            std::vector<double> savePitch(mPitch);
            for (int k = 0; k < mNumberOfKeys; ++k)
                mPitch[k] = getRecordedPitchET440(k);
            setAllSpectralComponents();
            mH_rec_moteur = computeEntropy();
            mPitch = savePitch;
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

        // 'reset' updates
        updatesSinceLastChange /= 2;

        //output for testing
        //writeAccumulator("0-accumulator.dat");
        //writeSpectrum(4,"tuned",mPitch[4]-getRecordedPitchET440(4));
        //writeSpectrum(16,"tuned",mPitch[16]-getRecordedPitchET440(16));
        //writeSpectrum(28,"tuned",mPitch[28]-getRecordedPitchET440(28));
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
            double oldpitch = mPitch[keynumber];
            double initialpitch =  mInitialPitch[keynumber];
            double tolerance = getTolerance(keynumber);
            double newpitch;
            do newpitch = std::round((oldpitch + (binomial(generator)-cents/2) / 10.0) * 10.0) / 10.0;
            while (((fabs(oldpitch-initialpitch) < tolerance and
                     fabs(newpitch-initialpitch) > tolerance)
                     or newpitch == oldpitch)
                    and not terminateThread());

            int oldShift = 0;
            const auto& oldSpectrum = mKeyShiftBank.spectrumForPitch(keynumber, oldpitch,
                mRecordedPitches[static_cast<size_t>(keynumber)], oldShift);
            mEntropyAccumulator.remove(oldSpectrum, oldShift);

            int newShift = 0;
            const auto& newSpectrum = mKeyShiftBank.spectrumForPitch(keynumber, newpitch,
                mRecordedPitches[static_cast<size_t>(keynumber)], newShift);
            const double Hnew = mEntropyAccumulator.evaluateAddition(newSpectrum, newShift);
            // Evaluate in read-only mode; only the winner is committed.
            if (Hnew < H)
            {
                mEntropyAccumulator.add(newSpectrum, newShift);
                mPitch[keynumber] = newpitch;
                acceptUpdate(keynumber, Hnew);
            }
            else
            {
                // A non-grid old pitch and candidate share the scratch slot.
                // Recreate the old sparse response before restoring it.
                int restoreShift = 0;
                const auto& restoreSpectrum = mKeyShiftBank.spectrumForPitch(
                    keynumber, oldpitch, mRecordedPitches[static_cast<size_t>(keynumber)], restoreShift);
                mEntropyAccumulator.add(restoreSpectrum, restoreShift);
            }
        }


        else
        // (b) perform a Monte Carlo trial in which a whole section is moved by +/- 1.
        {
            std::vector<double> savePitch(mPitch);
            int sign = (probdist(generator)<0.5 ? 1:-1);
            if (keynumber < mKeyNumberOfA4)
            {
                for (int k=0; k<=keynumber; ++k) mPitch[k]+=sign;
            }
            else
            {
                for (int k=keynumber; k<mNumberOfKeys; ++k) mPitch[k]+=sign;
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
                mPitch = savePitch;
                setAllSpectralComponents();
            }
        }

        // A complete key sweep is the numerical checkpoint for the
        // differential accumulator. Rebuild from the committed curve and
        // report the maximum bin error before replacing the old state.
        if (attemptsCounter % static_cast<uint64_t>(mNumberOfKeys) == 0)
        {
            const auto drift = mEntropyAccumulator.rebuild(
                mKeyShiftBank, mPitch, mRecordedPitches);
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
        std::vector<double> savePitch(mPitch);
        for (int k = 0; k < mNumberOfKeys; ++k)
            mPitch[k] = getRecordedPitchET440(k);
        setAllSpectralComponentsCommun();
        mH_rec_commun = computeEntropyCommun();

        mPitch = savePitch;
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
    //    LogI("DIAG AfterMC: key=%d mPitch=%.1f mInitialPitch=%.3f",
    //        k, mPitch[k], mInitialPitch[k]);
    // ========================================================

#if CONFIG_ENABLE_XMGRACE
    for (int k=0; k < mNumberOfKeys; ++k) writeSpectrum(k,"middle",mPitch[k]-getRecordedPitchET440(k));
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
        os << Key::IndexToFrequency(m) << "\t" << mEntropyAccumulator.values()[m] << std::endl;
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
