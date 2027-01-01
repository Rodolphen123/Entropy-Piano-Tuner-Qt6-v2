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
//     Évaluateur d'entropie (référentiels H_moteur et H_commun) (Lot 2.4)
//     Créé le : 28/11/2026
//=============================================================================

 // 
 // Évalue H_rec, H_courbe et ΔH dans deux référentiels :
 //   - H_moteur : chaîne de prétraitement complète de v2.
 //   - H_commun : chaîne figée (normalize → SPLA → renormalize → mollifier
 //                à scale=1, sans cap), indépendante du moteur et du modèle
 //                d'inharmonicité.
 //
 // Peut être utilisé pendant le calcul (par EntropyMinimizer) ou hors calcul
 // (par CalculationProgressGroup), pour répondre au bouton « Évaluer » et aux
 // retouches manuelles (MSG_CHANGE_TUNING_CURVE).
 //
 // La classe garde en mémoire les spectres prétraités des deux référentiels,
 // pour répondre en < 1 ms.

#include "entropyevaluator.h"

#include <algorithm>
#include <cmath>

#include "core/system/log.h"
#include "core/math/mathtools.h"
#include "auditorypreprocessing.h"

namespace entropyminimizerv2
{

int EntropyEvaluator::motorUpperCutoff(double highestFrequency, double configuredHz)
{
    const double frequency = std::isfinite(configuredHz) && configuredHz > 0.0
        ? configuredHz : highestFrequency;
    return std::clamp(MathTools::roundToInteger(Key::FrequencyToRealIndex(frequency)),
        101, Key::NumberOfBins - 100);
}

//-----------------------------------------------------------------------------
//                          Constructor / destructor
//-----------------------------------------------------------------------------

EntropyEvaluator::EntropyEvaluator(const Piano &piano) :
    mPiano(piano)
{}

EntropyEvaluator::~EntropyEvaluator() = default;

//-----------------------------------------------------------------------------
//                              prepare
//-----------------------------------------------------------------------------

bool EntropyEvaluator::prepare(const Parameters &params,
    const std::vector<Key::SpectrumType>* spectrumCalculate,
    const std::vector<Key::SpectrumType>* rawSpectra)
{
    const int N = mPiano.getKeyboard().getNumberOfKeys();

    // V2 (2.4): copie locale du Piano. Toutes les modifications (B
    // extrapolés, spectres prétraités) se font sur cette copie, jamais
    // sur mPiano. Ainsi les <spectrum> bruts restent intacts pour la
    // sauvegarde .ept.
    Piano localPiano(mPiano);

    // --- Cutoffs (identiques à ceux de EntropyMinimizer) ---
    const double highestFrequency =
        localPiano.getEqualTempFrequency(N - 1, 0, 440) * 1.13;
    mLowerCutoff = 100;
    mUpperCutoff = motorUpperCutoff(highestFrequency, params.upperCutoffHz);

    AuditoryPreprocessing AP(localPiano);

    // V2 (2.4): vérification de cohérence. Si échec, on ne prépare rien
    // et on laisse mPrepared = false, pour que l'UI n'affiche pas de
    // valeurs aberrantes.
    if (!AP.checkDataConsistency())
    {
        LogW("EntropyEvaluator::prepare: données inconsistantes, abandon");
        return false;
    }

    // ----------------------------------------------------------------
    // H_commun : chaîne figée (normalize → SPLA → renormalize → mollifier)
    // Pas de cleanSpectrum, pas de improveHighFrequencyPeaks, pas de
    // cutLowFrequencies. scale = 1, maxBassWidthCents = 1e9 (pas de cap).
    // On travaille sur des copies locales des spectres, localPiano n'est
    // pas modifié.
    // ----------------------------------------------------------------
    {
        AP.initializeSPLAFilter();

        mCommunSpectra.resize(N);
        mCommunSpectraCalculate.resize(N);
        for (int k = 0; k < N; ++k)
        {
            if (rawSpectra && (rawSpectra->size() != static_cast<size_t>(N)
                || (*rawSpectra)[k].size() != Key::NumberOfBins))
            {
                LogW("EntropyEvaluator::prepare: spectre brut invalide (touche %d)", k);
                return false;
            }
            Key::SpectrumType s = rawSpectra
                ? (*rawSpectra)[k] : localPiano.getKey(k).getSpectrum();
            AP.normalizeSpectrum(s);
            AP.convertToSPLA(s);
            AP.normalizeSpectrum(s);
            mCommunSpectraCalculate[k] = s;
            AP.applyMollifier(s, 1.0, 1e9);
            mCommunSpectra[k] = std::move(s);
        }
        LogI("EntropyEvaluator: H_commun préparé (%d touches, version %d)",
             N, COMMUN_CHAIN_VERSION);
    }

    // ----------------------------------------------------------------
    // H_moteur : réutiliser le résultat pré-mollification produit par le
    // moteur principal. Cela évite de retraiter une seconde fois toutes les
    // touches pour l'évaluation 2.4.
    // ----------------------------------------------------------------
    {
        mMoteurSpectraCalculate.resize(N);
        if (spectrumCalculate && spectrumCalculate->size() != static_cast<size_t>(N))
        {
            LogW("EntropyEvaluator::prepare: nombre de spectres moteur invalide");
            return false;
        }
        if (spectrumCalculate)
        {
            for (int k = 0; k < N; ++k)
            {
                if ((*spectrumCalculate)[k].size() != Key::NumberOfBins)
                {
                    LogW("EntropyEvaluator::prepare: taille de spectrumcalculate invalide (touche %d)", k);
                    return false;
                }
                mMoteurSpectraCalculate[k] = (*spectrumCalculate)[k];
                localPiano.getKey(k).getSpectrum() = (*spectrumCalculate)[k];
                AP.applyMollifier(localPiano.getKey(k), params.mollifierScale, params.maxBassWidth);
            }
        }
        else
        {
            // Compatibilité pour les appels qui ne fournissent pas encore le cache.
            AP.setHighFrequencyPeaksPolicy(params.highFrequencyPeaksPolicy);
            AP.setT4Options(params.t4Weight, mUpperCutoff);
            AP.setBassLowPartialsOptions(params.bassLowPartialsEnabled, params.bassLowPartialsWeight,
                params.bassLowPartialsExponent, params.bassLowPartialsRawRatioThreshold);
            AP.setBassPartialWeightProfile(params.bassPartialWeightProfile);
            AP.setBassPartialScope(params.bassPartialScope);
            if (params.highFrequencyPeaksPolicy == 3 || params.highFrequencyPeaksPolicy == 5 || params.highFrequencyPeaksPolicy == 7 || params.bassLowPartialsEnabled)
            {
                if (rawSpectra) AP.captureRawFundamentalFractions(*rawSpectra);
                else
                {
                    std::vector<Key::SpectrumType> raw;
                    raw.reserve(N);
                    for (int k = 0; k < N; ++k) raw.push_back(localPiano.getKey(k).getSpectrum());
                    AP.captureRawFundamentalFractions(raw);
                }
            }
            AP.setInharmonicityPolicy(params.inharmonicityPolicy);
            AP.setBreakKeyIndex(params.breakKeyIndex);
            AP.extrapolateInharmonicity();
            for (int k = 0; k < N; ++k) AP.normalizeSpectrum(localPiano.getKey(k));
            for (int k = 0; k < N; ++k) AP.cleanSpectrum(localPiano.getKey(k));
            for (int k = 0; k < N; ++k) AP.cutLowFrequencies(localPiano.getKey(k));
            AP.initializeSPLAFilter();
            for (int k = 0; k < N; ++k) AP.convertToSPLA(localPiano.getKey(k).getSpectrum());
            AP.improveBassLowPartials();
            AP.applyBassPartialWeights();
            AP.improveHighFrequencyPeaks();
            for (int k = 0; k < N; ++k)
                mMoteurSpectraCalculate[k] = localPiano.getKey(k).getSpectrum();
            for (int k = 0; k < N; ++k)
                AP.applyMollifier(localPiano.getKey(k), params.mollifierScale, params.maxBassWidth);
        }

        mMoteurSpectra.resize(N);
        for (int k = 0; k < N; ++k)
            mMoteurSpectra[k] = localPiano.getKey(k).getSpectrum();

        LogI("EntropyEvaluator: H_moteur préparé (%d touches)", N);
    }

    mPrepared = true;
    return true;
}

} // namespace entropyminimizerv2
