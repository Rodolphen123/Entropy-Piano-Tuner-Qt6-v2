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
//                               FFT Analyzer
//=============================================================================

#include "fftanalyzer.h"

#include <cmath>
#include <iostream>
#include <algorithm>
#include <utility>
#include <limits>
#include <map>
#include <numeric>

#include "../config.h"
#include "../system/log.h"
#include "../system/eptexception.h"
#include "../piano/piano.h"
#include "../math/mathtools.h"

namespace
{
    constexpr int HIGH_RES_ANALYSIS_SAMPLES = 32768;
    constexpr int HIGH_RES_ZERO_PADDING = 4;
    constexpr int HIGH_RES_EXTRACTOR_VERSION = 2;
    constexpr int HIGH_RES_MAX_PARTIAL = 25;
    constexpr int HIGH_RES_MAX_CANDIDATES_PER_PARTIAL = 5;
    constexpr double HIGH_RES_MIN_SNR = 6.0;
    constexpr double HIGH_RES_MIN_RELATIVE_INTENSITY = 0.005;
    constexpr double HIGH_RES_MAX_WINDOW_CENTS = 200.0;
    constexpr double HIGH_RES_XML_DEDUP_TOLERANCE_HZ = 0.05;
    constexpr double HIGH_RES_OUTLIER_CENTS = 15.0;

    struct HighResObservation
    {
        int n = 0;
        double frequencyHz = 0.0;
        double intensity = 0.0;
        double snrLinear = 0.0;
        double binWidthHz = 0.0;
    };

    struct HighResFit
    {
        bool valid = false;
        double alpha = 0.0;
        double beta = 0.0;
        double covAlphaAlpha = 0.0;
        double covAlphaBeta = 0.0;
        double covBetaBeta = 0.0;
        double weightedRmsCents = 0.0;
    };

    double medianValue(std::vector<double> values)
    {
        if (values.empty()) return 0.0;
        const size_t mid = values.size() / 2;
        std::nth_element(values.begin(), values.begin() + mid, values.end());
        const double upper = values[mid];
        if (values.size() % 2 != 0) return upper;
        std::nth_element(values.begin(), values.begin() + mid - 1, values.end());
        return 0.5 * (values[mid - 1] + upper);
    }

    double modelFrequency(double alpha, double beta, int n)
    {
        const double q = alpha + beta * n * n;
        return q > 0.0 ? n * std::sqrt(q) : 0.0;
    }

    double residualCents(double observedHz, double predictedHz)
    {
        if (observedHz <= 0.0 || predictedHz <= 0.0)
            return std::numeric_limits<double>::infinity();
        return 1200.0 * std::log(observedHz / predictedHz) / std::log(2.0);
    }

    bool fitWeighted(const std::vector<HighResObservation>& points, HighResFit& fit)
    {
        if (points.size() < 2) return false;

        double sw = 0.0, swx = 0.0, swxx = 0.0, swy = 0.0, swxy = 0.0;
        for (const auto& p : points)
        {
            if (p.n <= 0 || p.frequencyHz <= 0.0 || p.binWidthHz <= 0.0) continue;
            const double n = p.n;
            const double x = n * n;
            const double y = (p.frequencyHz / n) * (p.frequencyHz / n);

            // Fréquence interpolée : incertitude nominale de quantification
            // bin/sqrt(12). SNR sert au filtrage/candidats, pas de proxy de
            // variance tant que la relation SNR-incertitude n'est pas calibrée.
            const double varianceF = p.binWidthHz * p.binWidthHz / 12.0;
            const double dyDf = 2.0 * p.frequencyHz / (n * n);
            const double varianceY = dyDf * dyDf * varianceF;
            if (!(varianceY > 0.0) || !std::isfinite(varianceY)) continue;
            const double w = 1.0 / varianceY;

            sw += w;
            swx += w * x;
            swxx += w * x * x;
            swy += w * y;
            swxy += w * x * y;
        }

        const double determinant = sw * swxx - swx * swx;
        if (!(determinant > 0.0) || !std::isfinite(determinant)) return false;

        fit.alpha = (swy * swxx - swxy * swx) / determinant;
        fit.beta = (sw * swxy - swx * swy) / determinant;
        if (!(fit.alpha > 0.0) || !std::isfinite(fit.beta)) return false;

        double weightedCentsSse = 0.0;
        double totalWeight = 0.0;
        for (const auto& p : points)
        {
            const double n = p.n;
            const double x = n * n;
            const double y = (p.frequencyHz / n) * (p.frequencyHz / n);
            const double predicted = modelFrequency(fit.alpha, fit.beta, p.n);
            if (predicted <= 0.0) return false;
            const double varianceF = p.binWidthHz * p.binWidthHz / 12.0;
            const double dyDf = 2.0 * p.frequencyHz / (n * n);
            const double varianceY = dyDf * dyDf * varianceF;
            if (!(varianceY > 0.0)) continue;
            const double w = 1.0 / varianceY;
            const double residualC = residualCents(p.frequencyHz, predicted);
            weightedCentsSse += w * residualC * residualC;
            totalWeight += w;
        }

        // Les variances de mesure fournies à W sont déjà explicites : la
        // covariance nominale est donc (X'WX)^-1. Ne pas la redimensionner
        // par le résidu du fit, ce qui donnerait artificiellement SE(B)=0
        // lorsque peu de points s'ajustent presque parfaitement.
        fit.covAlphaAlpha = swxx / determinant;
        fit.covAlphaBeta = -swx / determinant;
        fit.covBetaBeta = sw / determinant;
        fit.weightedRmsCents = totalWeight > 0.0
            ? std::sqrt(weightedCentsSse / totalWeight) : 0.0;
        fit.valid = std::isfinite(fit.alpha) && std::isfinite(fit.beta)
            && std::isfinite(fit.weightedRmsCents);
        return fit.valid;
    }

    bool fitRobust(const std::vector<HighResObservation>& points,
                   HighResFit& fit,
                   std::vector<HighResObservation>& inliers)
    {
        if (points.size() < 3) return false;
        std::vector<double> slopes;
        slopes.reserve(points.size() * (points.size() - 1) / 2);
        for (size_t i = 0; i < points.size(); ++i)
            for (size_t j = i + 1; j < points.size(); ++j)
            {
                const double xi = points[i].n * points[i].n;
                const double xj = points[j].n * points[j].n;
                const double yi = std::pow(points[i].frequencyHz / points[i].n, 2.0);
                const double yj = std::pow(points[j].frequencyHz / points[j].n, 2.0);
                if (xj != xi) slopes.push_back((yj - yi) / (xj - xi));
            }
        if (slopes.empty()) return false;

        const double beta0 = medianValue(slopes);
        std::vector<double> intercepts;
        intercepts.reserve(points.size());
        for (const auto& p : points)
            intercepts.push_back(std::pow(p.frequencyHz / p.n, 2.0) - beta0 * p.n * p.n);
        const double alpha0 = medianValue(intercepts);
        if (!(alpha0 > 0.0)) return false;

        inliers.clear();
        for (const auto& p : points)
        {
            const double predicted = modelFrequency(alpha0, beta0, p.n);
            if (std::abs(residualCents(p.frequencyHz, predicted)) <= HIGH_RES_OUTLIER_CENTS)
                inliers.push_back(p);
        }
        if (inliers.size() < 3) return false;
        return fitWeighted(inliers, fit);
    }
}


//-----------------------------------------------------------------------------
//                                Constructor
//-----------------------------------------------------------------------------

FFTAnalyzer::FFTAnalyzer() :
    mOptimalSuperposition(),            // Array for peak superposition
    mCurrentKernelKey(nullptr)          // Initially no kernel
{}

Key::HighResPeaksMetadata FFTAnalyzer::extractHighResPeaks(
    const FFTWVector& rawPcm, int samplingRate, double f1SeedHz, double bSeed)
{
    Key::HighResPeaksMetadata result;
    result.extractorVersion = HIGH_RES_EXTRACTOR_VERSION;
    result.samplingRateHz = samplingRate;
    result.f1SeedHz = f1SeedHz;
    result.bSeed = bSeed;

    if (samplingRate <= 0 || f1SeedHz <= 0.0
        || rawPcm.size() < static_cast<size_t>(HIGH_RES_ANALYSIS_SAMPLES))
        return result;

    double peakAmplitude = 0.0;
    for (double sample : rawPcm)
        if (std::isfinite(sample)) peakAmplitude = std::max(peakAmplitude, std::abs(sample));
    if (peakAmplitude <= 0.0) return result;

    // Ignore only the trailing near-silence, then analyze the last 32768 PCM
    // samples so the sustain is favored over the attack transient.
    const double silenceThreshold = peakAmplitude * 1e-4;
    size_t end = rawPcm.size();
    while (end > 0 && std::abs(rawPcm[end - 1]) < silenceThreshold) --end;
    if (end < static_cast<size_t>(HIGH_RES_ANALYSIS_SAMPLES)) return result;
    const size_t begin = end - HIGH_RES_ANALYSIS_SAMPLES;

    const size_t fftSize = HIGH_RES_ANALYSIS_SAMPLES * HIGH_RES_ZERO_PADDING;
    FFTWVector windowed(fftSize, 0.0);
    double mean = 0.0;
    for (size_t i = 0; i < HIGH_RES_ANALYSIS_SAMPLES; ++i)
        mean += rawPcm[begin + i];
    mean /= HIGH_RES_ANALYSIS_SAMPLES;

    double windowSum = 0.0;
    for (size_t i = 0; i < HIGH_RES_ANALYSIS_SAMPLES; ++i)
    {
        const double hann = 0.5 * (1.0 - std::cos(
            2.0 * MathTools::PI * i / (HIGH_RES_ANALYSIS_SAMPLES - 1)));
        windowed[i] = (rawPcm[begin + i] - mean) * hann;
        windowSum += hann;
    }
    if (windowSum <= 0.0) return result;

    FFTComplexVector fft;
    mHighResFFT.calculateFFT(windowed, fft);
    if (fft.empty()) return result;

    result.analysisSamples = HIGH_RES_ANALYSIS_SAMPLES;
    result.fftSize = static_cast<int>(fftSize);
    result.zeroPaddingFactor = HIGH_RES_ZERO_PADDING;

    std::vector<double> amplitude(fft.size(), 0.0);
    for (size_t i = 1; i < fft.size(); ++i)
    {
        const double oneSided = (i + 1 == fft.size()) ? 1.0 : 2.0;
        amplitude[i] = oneSided * std::abs(fft[i]) / windowSum;
    }

    const double binWidthHz = static_cast<double>(samplingRate) / fftSize;
    const int maxPartial = std::min(HIGH_RES_MAX_PARTIAL,
        static_cast<int>(10000.0 / f1SeedHz));
    const int noiseRadius = std::max(8, std::min(256,
        MathTools::roundToInteger(3.0 / binWidthHz)));
    const int maxBin = static_cast<int>(amplitude.size()) - 2;

    // 1. Pré-calcul des fenêtres de recherche par rang [1, maxPartial]
    struct RankWindow
    {
        int n = 0;
        double predictedHz = 0.0;
        double halfWidthCents = 0.0;
        int firstBin = 0;
        int lastBin = -1;
    };

    std::vector<RankWindow> rankWindows;
    rankWindows.reserve(maxPartial);
    int globalFirstBin = maxBin + 1;
    int globalLastBin = 0;

    for (int n = 1; n <= maxPartial; ++n)
    {
        const double nd = static_cast<double>(n);
        const double fnInit = nd * f1SeedHz * std::sqrt(
            (1.0 + bSeed * nd * nd) / (1.0 + bSeed));
        if (!(fnInit > 0.0) || fnInit >= samplingRate * 0.5) continue;

        const double stretchCents = 866.0 * std::abs(bSeed) * (nd * nd - 1.0);
        const double halfWidthCents = std::min(HIGH_RES_MAX_WINDOW_CENTS, stretchCents + 15.0);
        const double factor = std::pow(2.0, halfWidthCents / 1200.0);
        const int firstBin = std::max(1, static_cast<int>(std::floor(fnInit / factor / binWidthHz)));
        const int lastBin = std::min(maxBin,
            static_cast<int>(std::ceil(fnInit * factor / binWidthHz)));
        if (lastBin - firstBin < 2) continue;

        rankWindows.push_back({ n, fnInit, halfWidthCents, firstBin, lastBin });
        globalFirstBin = std::min(globalFirstBin, firstBin);
        globalLastBin = std::max(globalLastBin, lastBin);
    }

    if (rankWindows.empty() || globalFirstBin > globalLastBin) return result;

    // 2. Détection des pics spectraux uniques (identifiés par leur bin FFT i)
    struct RawSpectralPeak
    {
        int bin = 0;
        double frequencyHz = 0.0;
        double intensity = 0.0;
        double snrLinear = 0.0;
    };

    std::vector<RawSpectralPeak> rawPeaks;
    double maxIntensity = 0.0;

    for (int i = globalFirstBin; i <= globalLastBin; ++i)
    {
        if (amplitude[i] < amplitude[i - 1] || amplitude[i] <= amplitude[i + 1])
            continue;

        // Vérifier que le bin i appartient à au moins une fenêtre de rang
        bool inAnyWindow = false;
        for (const auto& rw : rankWindows)
        {
            if (i >= rw.firstBin && i <= rw.lastBin)
            {
                inAnyWindow = true;
                break;
            }
        }
        if (!inAnyWindow) continue;

        std::vector<double> localNoise;
        const int left = std::max(1, i - noiseRadius);
        const int right = std::min(maxBin, i + noiseRadius);
        for (int j = left; j <= right; ++j)
            if (std::abs(j - i) > 3) localNoise.push_back(amplitude[j]);
        const double noise = medianValue(std::move(localNoise));
        const double snr = noise > 0.0
            ? std::min(1e6, amplitude[i] / noise) : 1e6;
        if (snr < HIGH_RES_MIN_SNR) continue;

        const double l = std::log(std::max(amplitude[i - 1], 1e-300));
        const double c = std::log(std::max(amplitude[i], 1e-300));
        const double r = std::log(std::max(amplitude[i + 1], 1e-300));
        const double curvature = l - 2.0 * c + r;
        double delta = std::abs(curvature) > 1e-12
            ? 0.5 * (l - r) / curvature : 0.0;
        delta = std::max(-0.5, std::min(0.5, delta));

        const double freqHz = (i + delta) * binWidthHz;
        rawPeaks.push_back({ i, freqHz, amplitude[i], snr });
        maxIntensity = std::max(maxIntensity, amplitude[i]);
    }

    if (rawPeaks.empty() || maxIntensity <= 0.0) return result;

    // 3. Plancher d'intensité relative (0.005 * I_max)
    const double minIntensity = HIGH_RES_MIN_RELATIVE_INTENSITY * maxIntensity;
    std::vector<RawSpectralPeak> filteredPeaks;
    filteredPeaks.reserve(rawPeaks.size());
    for (const auto& p : rawPeaks)
    {
        if (p.intensity >= minIntensity)
            filteredPeaks.push_back(p);
    }

    // 4. Tri déterministe : intensité décroissante, puis fréquence croissante
    std::sort(filteredPeaks.begin(), filteredPeaks.end(),
        [](const RawSpectralPeak& a, const RawSpectralPeak& b) {
            if (a.intensity != b.intensity) return a.intensity > b.intensity;
            return a.frequencyHz < b.frequencyHz;
        });

    // 5. Bijection partielle gloutonne (« un pic, un rang »)
    std::vector<bool> claimedRanks(maxPartial + 1, false);
    std::map<int, std::vector<RawSpectralPeak>> assignedByRank;

    for (const auto& peak : filteredPeaks)
    {
        int bestRank = -1;
        double bestAbsCents = std::numeric_limits<double>::infinity();

        for (const auto& rw : rankWindows)
        {
            if (claimedRanks[rw.n]) continue;
            if (peak.bin < rw.firstBin || peak.bin > rw.lastBin) continue;

            const double absCents = std::abs(residualCents(peak.frequencyHz, rw.predictedHz));
            if (absCents <= rw.halfWidthCents)
            {
                // Départage déterministe : si même |Δc|, retenir le plus petit rang n
                if (absCents < bestAbsCents || (absCents == bestAbsCents && rw.n < bestRank))
                {
                    bestAbsCents = absCents;
                    bestRank = rw.n;
                }
            }
        }

        if (bestRank > 0)
        {
            claimedRanks[bestRank] = true;
            assignedByRank[bestRank].push_back(peak);
        }
    }

    // 6. Construction de result.candidates dans l'ordre croissant des rangs n
    for (const auto& entry : assignedByRank)
    {
        const int n = entry.first;
        int candidateIndex = 1;
        for (const auto& peak : entry.second)
        {
            result.candidates.push_back({ n, peak.frequencyHz,
                peak.intensity, peak.snrLinear, candidateIndex++ });
            if (candidateIndex > HIGH_RES_MAX_CANDIDATES_PER_PARTIAL) break;
        }
    }

    return result;
}


Key::HighResInharmonicityEstimate FFTAnalyzer::estimateHighResInharmonicity(
    const Key::HighResPeaksMetadata& peaks)
{
    Key::HighResInharmonicityEstimate estimate;

    // 1. Vérification des métadonnées de base (accepte extractorVersion 1 et 2)
    if (peaks.version != 1
        || (peaks.extractorVersion != 1 && peaks.extractorVersion != 2)
        || peaks.samplingRateHz <= 0.0 || peaks.fftSize <= 0
        || peaks.analysisSamples <= 0 || peaks.candidates.empty()) {
        LogI("HighResB diag: ABANDON (metadata invalide ou candidates vide)");
        return estimate;
    }

    const double binWidthHz = peaks.samplingRateHz / peaks.fftSize;

    // 1bis. Post-sécurité à la relecture XML : déduplication par fréquence (±0.05 Hz)
    // Conserve uniquement l'occurrence dont l'écart |Δc| à f_pred(n) est minimal.
    std::vector<Key::HighResPeakCandidate> validRaw;
    validRaw.reserve(peaks.candidates.size());
    int rejectedSnr = 0;

    for (const auto& p : peaks.candidates)
    {
        if (p.n <= 0 || p.frequencyHz <= 0.0 || p.snrLinear < HIGH_RES_MIN_SNR) {
            rejectedSnr++;
            continue;
        }
        validRaw.push_back(p);
    }

    auto seedErrorCents = [&peaks](const Key::HighResPeakCandidate& p) -> double {
        if (peaks.f1SeedHz <= 0.0) return std::numeric_limits<double>::infinity();
        const double nd = static_cast<double>(p.n);
        const double bSeed = std::max(0.0, peaks.bSeed);
        const double fnPred = nd * peaks.f1SeedHz * std::sqrt(
            (1.0 + bSeed * nd * nd) / (1.0 + bSeed));
        return std::abs(residualCents(p.frequencyHz, fnPred));
        };

    // Trier par fréquence croissante pour regrouper les doublons à ±0.05 Hz
    std::sort(validRaw.begin(), validRaw.end(),
        [](const Key::HighResPeakCandidate& a, const Key::HighResPeakCandidate& b) {
            if (a.frequencyHz != b.frequencyHz) return a.frequencyHz < b.frequencyHz;
            return a.n < b.n;
        });

    std::vector<Key::HighResPeakCandidate> deduped;
    deduped.reserve(validRaw.size());
    int dedupRemoved = 0;

    for (const auto& cand : validRaw)
    {
        if (!deduped.empty()
            && std::abs(cand.frequencyHz - deduped.back().frequencyHz) <= HIGH_RES_XML_DEDUP_TOLERANCE_HZ)
        {
            ++dedupRemoved;
            const double prevErr = seedErrorCents(deduped.back());
            const double currErr = seedErrorCents(cand);
            if (currErr < prevErr || (currErr == prevErr && cand.n < deduped.back().n))
            {
                deduped.back() = cand;
            }
        }
        else
        {
            deduped.push_back(cand);
        }
    }

    if (dedupRemoved > 0)
    {
        LogI("HighResB dedup (f1=%.1f Hz): %d doublons retirés", peaks.f1SeedHz, dedupRemoved);
    }

    std::map<int, std::vector<HighResObservation>> groups;
    for (const auto& p : deduped)
    {
        groups[p.n].push_back({ p.n, p.frequencyHz, p.intensity, p.snrLinear, binWidthHz });
    }

    LogI("HighResB diag: total=%d, rejetés SNR=%d, dedup=%d, groupes (rangs distincts)=%d",
        static_cast<int>(peaks.candidates.size()), rejectedSnr, dedupRemoved,
        static_cast<int>(groups.size()));


    // 3. Vérification du nombre de rangs
    if (groups.size() < 3) {
        LogI("HighResB diag: ABANDON (moins de 3 rangs distincts)");
        return estimate;
    }

    auto strongest = [](const std::vector<HighResObservation>& group) {
        return *std::max_element(group.begin(), group.end(),
            [](const HighResObservation& a, const HighResObservation& b) {
                return a.snrLinear < b.snrLinear;
            });
        };

    auto closestToModel = [](const std::vector<HighResObservation>& group,
        double alpha, double beta) {
            return *std::min_element(group.begin(), group.end(),
                [alpha, beta](const HighResObservation& a, const HighResObservation& b) {
                    const double da = std::abs(residualCents(a.frequencyHz,
                        modelFrequency(alpha, beta, a.n)));
                    const double db = std::abs(residualCents(b.frequencyHz,
                        modelFrequency(alpha, beta, b.n)));
                    if (da == db) return a.snrLinear > b.snrLinear;
                    return da < db;
                });
        };

    // 4. Première passe : rangs <= 6
    std::vector<HighResObservation> selected;
    for (const auto& group : groups)
        if (group.first <= 6) selected.push_back(strongest(group.second));

    HighResFit lowFit;
    std::vector<HighResObservation> lowInliers;
    const bool lowFitValid = fitRobust(selected, lowFit, lowInliers);
    LogI("HighResB diag: passe 1 (rangs<=6) -> %d pics, fitRobust=%s, inliers=%d",
        static_cast<int>(selected.size()), lowFitValid ? "OK" : "ECHEC", static_cast<int>(lowInliers.size()));

    // 5. Deuxième passe : rangs > 6
    for (const auto& group : groups)
    {
        if (group.first <= 6) continue;
        selected.push_back(lowFitValid
            ? closestToModel(group.second, lowFit.alpha, lowFit.beta)
            : strongest(group.second));
    }
    std::sort(selected.begin(), selected.end(),
        [](const HighResObservation& a, const HighResObservation& b) { return a.n < b.n; });

    // 6. Premier fit global
    HighResFit fit;
    std::vector<HighResObservation> inliers;
    if (!fitRobust(selected, fit, inliers)) {
        LogI("HighResB diag: ABANDON (fitRobust global a échoué sur %d pics)", static_cast<int>(selected.size()));
        return estimate;
    }
    LogI("HighResB diag: fit global 1 -> inliers=%d", static_cast<int>(inliers.size()));

    // 7. Re-sélection et deuxième fit (re-centrage)
    selected.clear();
    for (const auto& group : groups)
        selected.push_back(closestToModel(group.second, fit.alpha, fit.beta));
    std::sort(selected.begin(), selected.end(),
        [](const HighResObservation& a, const HighResObservation& b) { return a.n < b.n; });

    if (!fitRobust(selected, fit, inliers)) {
        LogI("HighResB diag: ABANDON (fitRobust final a échoué sur %d pics)", static_cast<int>(selected.size()));
        return estimate;
    }
    LogI("HighResB diag: fit global 2 (final) -> inliers=%d", static_cast<int>(inliers.size()));

    // 8. Remplissage de l'estimation
    estimate.validPartials = static_cast<int>(inliers.size());
    if (!inliers.empty()) {
        estimate.minPartial = inliers.front().n;
        estimate.maxPartial = inliers.back().n;
    }
    estimate.B = fit.beta / fit.alpha;
    const double f1Squared = fit.alpha + fit.beta;
    if (f1Squared > 0.0) estimate.f1Hz = std::sqrt(f1Squared);
    estimate.weightedRmsCents = fit.weightedRmsCents;

    const double dBdAlpha = -fit.beta / (fit.alpha * fit.alpha);
    const double dBdBeta = 1.0 / fit.alpha;
    const double varianceB = dBdAlpha * dBdAlpha * fit.covAlphaAlpha
        + dBdBeta * dBdBeta * fit.covBetaBeta
        + 2.0 * dBdAlpha * dBdBeta * fit.covAlphaBeta;
    estimate.standardErrorB = varianceB > 0.0 ? std::sqrt(varianceB) : 0.0;

    // 9. Vérification des conditions d'identifiabilité
    const int rankSpan = estimate.maxPartial * estimate.maxPartial
        - estimate.minPartial * estimate.minPartial;
    const bool physical = estimate.B >= 1e-6 && estimate.B <= 0.05
        && estimate.f1Hz > 0.0;

    LogI("HighResB diag: FINAL -> B=%.2e f1=%.1f, validPartials=%d (min 4), maxPartial=%d (min 6), rankSpan=%d (min 30), physical=%s",
        estimate.B, estimate.f1Hz, estimate.validPartials, estimate.maxPartial, rankSpan, physical ? "OK" : "ECHEC");

    estimate.identifiable = physical && estimate.validPartials >= 4
        && estimate.maxPartial >= 6 && rankSpan >= 30;

    if (!estimate.identifiable) {
        LogI("HighResB diag: => REJETÉ (identifiable=0)");
    }

    // 10. Validation croisée (inchangée)
    if (inliers.size() >= 5)
    {
        const size_t trainCount = std::max<size_t>(3, inliers.size() / 2);
        if (inliers.size() - trainCount >= 2)
        {
            std::vector<HighResObservation> train(inliers.begin(), inliers.begin() + trainCount);
            HighResFit cvFit;
            if (fitWeighted(train, cvFit))
            {
                double sumSquared = 0.0;
                for (auto it = inliers.begin() + trainCount; it != inliers.end(); ++it)
                {
                    const double error = residualCents(it->frequencyHz,
                        modelFrequency(cvFit.alpha, cvFit.beta, it->n));
                    sumSquared += error * error;
                }
                estimate.crossValidationRmsCents = std::sqrt(
                    sumSquared / static_cast<double>(inliers.size() - trainCount));
                estimate.crossValidationAvailable = true;
            }
        }
    }

    // --- Calcul du score de confiance C (CDC 1.9.5) ---
    double cK = 0.0, cSpan = 0.0, cRms = 0.0, cSe = 0.0;

    if (estimate.identifiable) {
        // 1. Confiance sur le nombre de partiels (K >= 4, idéal >= 6)
        cK = std::min(1.0, estimate.validPartials / 6.0);

        // 2. Confiance sur l'étendue des rangs (idéal >= 50)
        cSpan = std::min(1.0, rankSpan / 50.0);

        // 3. Confiance sur le résidu RMS (idéal < 5 cents, pénalité au-delà)
        cRms = std::max(0.0, 1.0 - (estimate.weightedRmsCents / 10.0));

        // 4. Confiance sur l'erreur relative de B (SE(B)/B)
        if (estimate.B > 0.0) {
            const double relErr = estimate.standardErrorB / estimate.B;
            cSe = std::max(0.0, 1.0 - (relErr * 2.0)); // pénalise si l'erreur > 50%
        }

        // Score combiné (moyenne géométrique pour pénaliser si un critère est très bas)
        estimate.confidence = std::pow(cK * cSpan * cRms * cSe, 0.25);
    }
    else {
        estimate.confidence = 0.0;
    }

    LogI("HighResB diag: confidence=%.3f (cK=%.2f, cSpan=%.2f, cRms=%.2f, cSe=%.2f)",
        estimate.confidence, cK, cSpan, cRms, cSe);

    return estimate; // <-- C'est ici que la fonction se termine normalement

    return estimate;
}


//-----------------------------------------------------------------------------
//		     Main worker function running in an independent thread
//-----------------------------------------------------------------------------

///////////////////////////////////////////////////////////////////////////////
/// \brief Main analyzing function
/// \param piano Pointer to the piano
/// \param finalFFT Data of the final fourier transformation
/// \param sampling rate the sampling rate
/// \param finalKey the identified key
/// \returns Shared pointer of the detected key and idendified data
///
/// This function controls the main tasks of the FFTAnalyzer and is
/// used by the SignalAnalyzer to analyze the final fft.
///////////////////////////////////////////////////////////////////////////////

std::pair<FFTAnalyzerErrorTypes, std::shared_ptr<Key> > FFTAnalyzer::analyse (
        const Piano *piano,
        FFTDataPointer finalFFT,
        int finalKey,
        const FFTWVector* rawPcm)
{
    // consisty check
    EptAssert(piano, "Piano has to be set");
    EptAssert(finalFFT, "FFT has to exist");
    EptAssert(finalKey >= 0, "The final key has to be set.");

    std::shared_ptr<Key> key;  // the key output

    // dont handle an invalid fft's
    if (!finalFFT->isValid()) {
        LogD("Received invalid FFT to analyse. Cancel the analysis.");
        return std::make_pair(FFTAnalyzerErrorTypes::ERR_DATA, key);
    }


    // Start with the analysis
    LogV("FFTAnalyzer started");

    // Map the final FFT to a logarithmically binned spectrum:
    static SpectrumType spectrum(NumberOfBins);
    constructLogBinnedSpectrum(finalFFT, spectrum);
    Write("4-final-logspec.dat", spectrum);

    // In the first two octaves the ground frequency f1 is very weak
    // or even non-existing. Here we use instead the 2nd or 4th partial
    // for the frequency estimation. This function computes how many
    // octaves we intend to shift:

    auto octaves = [this] (int keynumber, int keyNumberOfA)
    {
        int distance = keyNumberOfA - keynumber;
        if (distance > 36) return 2;
        else if (distance > 24) return 1;
        else return 0;
    };

    // First frequency estimate without inharmonicity
    double factor = pow(2.0,octaves(finalKey, piano->getKeyboard().getKeyNumberOfA4()));
    double f1 = factor * estimateFrequency(finalKey, piano->getConcertPitch(), piano->getKeyboard().getKeyNumberOfA4());
    int m = Key::FrequencyToIndex(f1);
    double f = Key::IndexToFrequency(locatePeak(spectrum,m,40)) / factor;

    LogV("FFTAnalyzer: Estimated frequency f = %f, key = %d", f, finalKey);


    if (f>20 and f<6000)
    {
        // Inharmonicity estimation.
        double B = estimateInharmonicity(finalFFT, spectrum,f);
        LogV("FFTAnalyzer: Inharmonicity    B = %f", B);

        // Correct frequency, taking inharmonicty into account
        f = findAccuratePeakFrequency(finalFFT, factor*f)/factor/sqrt((1+B*factor*factor)/(1+B));
        LogV("FFTAnalyzer: Accurate frequency f = %f", f);

        // Quality check by collapsing higher partials (except of highest ocatave)
        double Q=0;
        if (f<2200)
        {
            Q = estimateQuality();
            LogV("FFTAnalyzer: Quality measure (cents)    Q = %f", Q);

            double cents = (f <= 1000.0 && mOptimalSuperpositionPartials >= 3)
                ? estimateFrequencyShift() : 0.0;
            LogV("FFTAnalyzer: frequency correction cents C = %f", cents);
            f *= pow(2.0, cents / 1200.0);
            LogV("FFTAnalyzer: corrected frequency f = %f", f);
        }

        // Create a new key:
        // This is done with a shared pointer, meaning that the instance
        // will be deleted automatically if it is no longer used
        key.reset(new Key());

        key->setRecordedFrequency(f);
        key->setMeasuredInharmonicity(B);
        key->setRecognitionQuality(Q);
        key->setSpectrum(spectrum);
        key->setRecorded(true);

        auto peaks = identifyPeaks(finalFFT, spectrum,f,B);
        // %zu is c++ standard, but windows doenst support this... workaround use int
        LogV("FFTAnalyzer: found %i peaks.", static_cast<int>(peaks.size()));
        key->setPeaks(peaks);

        // Voie B (CDC 1.9) : diagnostic additionnel à partir du PCM brut.
        // L'extraction ne remplace pas le B historique ci-dessus.
        if (rawPcm && finalFFT->samplingRate > 0)
        {
            auto highRes = extractHighResPeaks(*rawPcm, finalFFT->samplingRate,
                f, getExpectedInharmonicity(f));
            if (!highRes.candidates.empty())
            {
                key->setHighResPeaks(highRes);
                const auto estimate = estimateHighResInharmonicity(highRes);
                key->setHighResInharmonicityEstimate(estimate);
                LogI("HighResB key=%d: peaks=%d identifiable=%d f1=%.6f B=%.8g C=%.4f K=%d n=%d..%d",
                    finalKey, static_cast<int>(highRes.candidates.size()),
                    estimate.identifiable ? 1 : 0, estimate.f1Hz, estimate.B,
                    estimate.confidence, estimate.validPartials,
                    estimate.minPartial, estimate.maxPartial);
                LogI("HighResB cross-check key=%d: B_legacy=%.8g B_spectral=%.8g deltaB=%.8g",
                    finalKey, key->getMeasuredInharmonicity(), estimate.B,
                    estimate.B - key->getMeasuredInharmonicity());
            }
        }
    }
    else
    {
        LogW("Frequence %f is out of bounds", f);
        return std::make_pair(FFTAnalyzerErrorTypes::ERR_FREQUENCY_OUT_OF_BOUNDS, key);
    }

    LogV("leaving FFTAnalyzer thread.");

    return std::make_pair(FFTAnalyzerErrorTypes::ERR_NONE, key);
}

//-----------------------------------------------------------------------------
//                 Determine the frequency of a known key
//-----------------------------------------------------------------------------

///////////////////////////////////////////////////////////////////////////////
/// \brief FFTAnalyzer::detectFrequencyOfKnownKey
/// \param finalFFT
/// \param piano
/// \param key
/// \param keyIndex
/// \return
///////////////////////////////////////////////////////////////////////////////

FrequencyDetectionResult FFTAnalyzer::detectFrequencyOfKnownKey (
        FFTDataPointer finalFFT,
        const Piano *piano,
        const Key &key,
        int keyIndex)
{
    // consisty check
    EptAssert(piano, "Piano has to be set");
    EptAssert(finalFFT, "FFT has to exist");
    EptAssert(finalFFT->isValid(), "The FFT data is not valid");
    EptAssert(keyIndex >= 0, "The final key has to be set.");

    // Create a shared pointer in which the result will be stored:
    FrequencyDetectionResult result = std::make_shared<FrequencyDetectionResultStruct>();

    // This is the frequency to which we would like to tune the string
    double targetFrequency = piano->getConcertPitch()/440.0 *
                             key.getComputedFrequency();

    if (targetFrequency <= 20 or targetFrequency > 10000)
    {
        result->error = FFTAnalyzerErrorTypes::ERR_NO_COMPUTED_FREQUENCY;
        return result;
    }

    // Define the frequency which corresponds to the middle of the array
    double centerFrequency = key.getRecordedFrequency();
    if (centerFrequency<=10) centerFrequency = targetFrequency;

    // Map the final FFT to a logarithmically binned spectrum:
    SpectrumType spectrum(NumberOfBins);
    constructLogBinnedSpectrum(finalFFT, spectrum);

    // Define the search size around the center frequency in cents
    const int searchSize = 200;
    TuningDeviationCurveType out(searchSize), zoomedPeak (searchSize);


    // First method: Simply magnify the lowest peak
    if (not key.isRecorded())
    {
        double maximum = 0;
        double middle = centerFrequency;
        if (piano->getKeyboard().getKeyNumberOfA4()-keyIndex > 24)
        {
            double B = piano->getExpectedInharmonicity(centerFrequency);
            middle *= 2 * sqrt((1+4*B)/(1+B));
        }

        for (int i=0; i<searchSize; ++i)
        {
            int m = Key::FrequencyToRealIndex(middle) - searchSize/2 + i;
            if (m>0 and m<static_cast<int>(spectrum.size()))
            {
                double value = spectrum[m] * spectrum[m];
                if (value > maximum) maximum = value;
                zoomedPeak[i] = value;
            }
        }
        if (maximum < 1E-15)
        {
            result->error = FFTAnalyzerErrorTypes::ERR_NO_PEAK_AMPLITUDE;
            return result;
        }
        for (auto &element : zoomedPeak) element /= maximum;
        out = std::move(zoomedPeak);
    }

    // else if the key has been recorded explicitely we use the method developed
    // by Christoph. It uses an inverse kernel convolution
    else
    {


        // create the kernel of the key, if the key changed
        if (&key != mCurrentKernelKey)
        {
            mCurrentKernel = constructKernel(key.getSpectrum());
            mCurrentKernelKey = &key;
        }

        // compute the deviation
        out = computeTuningDeviation(mCurrentKernel, spectrum, searchSize);
    }

    int maxIndex = MathTools::findMaximum(out);
    double index = MathTools::weightedArithmetricMean(out, std::max(maxIndex - 10, 0), maxIndex + 10);
    index -= searchSize / 2;

    double detectedFrequency = centerFrequency * std::pow(2.0, (index) / 1200.0);
    EptAssert(detectedFrequency > 1 && detectedFrequency < 20000, "Unallowed frequency range");

    int computedIndex = MathTools::roundToInteger(log(targetFrequency / centerFrequency) * 1200 / MathTools::LOG2);


    result->deviationInCents = static_cast<int>(index - computedIndex);
    result->detectedFrequency = detectedFrequency;
    result->positionOfMaximum = index;
    result->tuningDeviationCurve = std::move(out);

    LogV("Deviation %d, comp index %d", result->deviationInCents, computedIndex);

    return result;
}

//-----------------------------------------------------------------------------
//                 Construct logarithmically binned spectrum
//-----------------------------------------------------------------------------

///////////////////////////////////////////////////////////////////////////////
/// \brief Construct logarithmically binned spectrum from the mFinalFFT.
///
/// The FFT analysis yields a Fourier transform with an index which is linear
/// in the frequency. For the tuning process, however, we need a spectrum
/// which is logarithmic in the frequency. Only then it is possible to tune
/// the key by simply shifting the index of the spectrum. This function
/// transforms the incoming FFT into a logarithmically binned spectrum.
/// The dimension NumberOfBins is copied from the constant in class Key.
/// The actual map between the indices can be found in Key::IndexToFrequency.
///
/// \param fftData Data of the fourier transform
/// \param spectrum Vector holding the logarithmically binned spectrum.
///////////////////////////////////////////////////////////////////////////////

void FFTAnalyzer::constructLogBinnedSpectrum(FFTDataPointer fftData, SpectrumType &spectrum)
{
    LogD("constructLogBinnedSpectrum: N_fft = %d, getNfft() = %d",
        fftData->N_fft, fftData->getNfft());
   // const double b = 2.0 * fftData->fft.size() / fftData->samplingRate;
    const double b = fftData->getNfft() / static_cast<double>(fftData->samplingRate);
    std::function<double(double)> mtoq = [this,b] (double m)
             { return b * Key::IndexToFrequency(m); };
    MathTools::coarseGrainSpectrum (fftData->fft,spectrum,mtoq,0.25);
    MathTools::normalize(spectrum);
}

FFTAnalyzer::SpectrumType FFTAnalyzer::constructKernel(const SpectrumType &originalSpectrum)
{
    SpectrumType kernel(NumberOfBins);
    FFTComplexVector fftOfOriginal;
    mFFT.calculateFFT(originalSpectrum, fftOfOriginal);
    for (FFTComplexType &c : fftOfOriginal) {
        c = c / (c.real() * c.real() + c.imag() * c.imag());
    }
    mFFT.calculateFFT(fftOfOriginal, kernel);
    return kernel;
}

TuningDeviationCurveType FFTAnalyzer::computeTuningDeviation(
        const SpectrumType &kernel, const SpectrumType &signal, int searchSize)
{
    const int searchOffset = searchSize / 2;
    TuningDeviationCurveType out(searchSize);

    // in a range of 50 ct find the maximum when folding the kernel with the spectrum
    for (int j = -searchOffset; j < searchSize - searchOffset; j++) {
        out[j + searchOffset] = 0;
        for (int i = 0; i < NumberOfBins; i++) {
            out[j + searchOffset] += kernel[(i - j + NumberOfBins) % NumberOfBins] * signal[i];
        }
    }

    return out;
}

//-----------------------------------------------------------------------------
//       Locate a single peak in the logarithmically binned spectrum
//-----------------------------------------------------------------------------

///////////////////////////////////////////////////////////////////////////////
/// Search for a local peak in the logarithmically binned spectrum
/// \param spectrum : Logarithmically binned spectrum
/// \param m : Spectral index
/// \param width : Searching width in +/- cents
/// \return Integer index where the maximum is lodated
//////////////////////////////////////////////////////////////////////////////

int FFTAnalyzer::locatePeak (const SpectrumType &spectrum, int m, int width)
{
    EptAssert(spectrum.size()==static_cast<size_t>(NumberOfBins)
              and spectrum.size()>0, "Inconsistent arguments");
    if (m<width or m>NumberOfBins-width) return 0;
    return MathTools::findMaximum (spectrum,m-width,m+width);
}


//-----------------------------------------------------------------------------
//       Interpolate the position of the maximum
//-----------------------------------------------------------------------------

///////////////////////////////////////////////////////////////////////////////
/// Search for a local peak in the logarithmically binned spectrum.
/// Optimize the index as a floating-point value
/// \param spectrum : Logarithmically binned spectrum
/// \param m : Spectral index
/// \param width : Searching width in +/- cents
/// \return Index where the maximum is located
//////////////////////////////////////////////////////////////////////////////

double FFTAnalyzer::interpolatePeakPosition (const SpectrumType &spectrum, int m, int width)
{
    EptAssert(spectrum.size()==static_cast<size_t>(NumberOfBins)
              and spectrum.size()>0, "Inconsistent arguments");
    if (m<width+1 or m>NumberOfBins-width-1) return 0;
    int mmax = MathTools::findMaximum (spectrum,m-width,m+width);
    double y1=spectrum[mmax-1], y2=spectrum[mmax], y3=spectrum[mmax+1];
    double N = y1 - 2*y2 + y3;
    if (N == 0) return mmax;
    else
    {
        double correction = (y1-y3)/2/N;
        if (fabs(correction)<1) return mmax+correction;
        else return mmax;
    }
}


//-----------------------------------------------------------------------------
//	Find the nearest key to a given frequency, assuming average stretch
//-----------------------------------------------------------------------------

///////////////////////////////////////////////////////////////////////////////
/// \brief Compute the number of the nearest key.
///
/// This function uses a heuristic average tuning curve to estimate the
/// most likely number of the key for a given frequency.
/// \param f : Frequency in Hz.
/// \return Key number.
///////////////////////////////////////////////////////////////////////////////

int FFTAnalyzer::findNearestKey (double f, double conertPitch, int numberOfKeys, int keyNumberOfA)
{
    EptAssert(conertPitch>390 or conertPitch<500,"Concert pitch unreasonable.");
    // Approximate distance in keys from A-440:
    double d = 17.3123*log(f / conertPitch);
    // Average stretch polynomial, giving the expected deviation in cents
    double c =0.000019394+0.079694594*d-0.003718646*d*d+0.000450934*d*d*d + 0.000003724*d*d*d*d;
    int k=-1; k = static_cast<int>(keyNumberOfA + d-c/100+0.5);
    return (k>=0 and k<numberOfKeys ? k : -1);
}


//-----------------------------------------------------------------------------
//                 Roughly frequency estimate for a given key
//-----------------------------------------------------------------------------

///////////////////////////////////////////////////////////////////////////////
/// \brief Estimate the frequency for a given keynumber.
///
/// This function uses a heuristic average tuning curve to roughly estimate
/// the frequency of a given key. This function can be seen as an inverse of
/// findNearestKey.
/// \param keynumber : Number of the key
/// \return Frequency in Hz with respect to the actual mConcertPitch.
///////////////////////////////////////////////////////////////////////////////

double FFTAnalyzer::estimateFrequency (int keynumber, double concertPitch, int keyNumberOfA)
{
    EptAssert(concertPitch>390 or concertPitch<500,"Concert pitch unreasonable.");
    // Distance in keys from A-440:
    double d = keynumber - keyNumberOfA;
    // Average stretch polynomial, giving the expected deviation in cents
    double c =0.000019394+0.079694594*d-0.003718646*d*d+
            0.000450934*d*d*d + 0.000003724*d*d*d*d;
    return pow(2.0, d/12+c/1200) * concertPitch;
}


//-----------------------------------------------------------------------------
//      Find accurate frequency of the peak in original spectrum
//-----------------------------------------------------------------------------

///////////////////////////////////////////////////////////////////////////////
/// \brief Find the accurate frequency of a spectral peak in the original FFT.
///
/// The logarithmically binned spectrum has a resolution of one cent. However,
/// the spectral peaks are not always mapped faithfully but their location
/// may be slightly different (due to the integration involved in the mapping).
/// To eliminate this uncertainty, the present function looks for the maximum
/// of the spectral line in the original FFT and returns its frequency.
/// \param f : Estimate of the frequency where the peak is supposed to be.
/// \param cents : Width of the search window around f in cents.
/// \return : Frequency in Hz.
///////////////////////////////////////////////////////////////////////////////

double FFTAnalyzer::findAccuratePeakFrequency(FFTDataPointer fftData, double f, int cents)
{
    // Define the bounds in which the peak will be searched
    const double factor = 1.0 + 0.000577623 * cents;
    // const double b = 2.0 * fftData->fft.size() / fftData->samplingRate;
    const double b = fftData->getNfft() / static_cast<double>(fftData->samplingRate);
    int q1 = MathTools::roundToInteger(b * f / factor);
    int q2 = MathTools::roundToInteger(b * f * factor);

    // search for the maximum
    if (q1 > 0 and q2 < static_cast<int>(fftData->fft.size()))
    {
        double fftmax = 0;
        int qmax = q1;
        for (int q = q1; q < q2; ++q) if (fftData->fft[q] > fftmax)
        {
            fftmax = fftData->fft[q]; qmax = q;
        }

        // Sub-bin parabolic interpolation on ln(amplitude) (C9).
        // Guard qmax at the edges of the search window: if the maximum is
        // at the boundary, there is no reliable parabola, return the bin.
        if (qmax > q1 and qmax < q2 - 1 and fftData->fft[qmax] > 0)
        {
            const double y1 = std::log(fftData->fft[qmax - 1] + 1e-300);
            const double y2 = std::log(fftData->fft[qmax] + 1e-300);
            const double y3 = std::log(fftData->fft[qmax + 1] + 1e-300);
            const double denom = y1 - 2.0 * y2 + y3;
            if (denom != 0.0)
            {
                const double delta = (y1 - y3) / (2.0 * denom);
                if (std::fabs(delta) < 1.0)
                    return (qmax + delta) / b;
            }
        }
        return qmax / b;
    }
    else return f;
}


//-----------------------------------------------------------------------------
//			 Compute rough estimate for the expected inharmonicity
//-----------------------------------------------------------------------------

///////////////////////////////////////////////////////////////////////////////
/// This function provides a very rough estimate of the expected
/// inharmonicity coefficient of an average upright. It is used
/// improve the expectation where the spectral lines should be located
/// in the spectrum during key recognition.
///
/// \param f : frequency in Hz
/// \return Inharmonicity coefficient B
///////////////////////////////////////////////////////////////////////////////

double FFTAnalyzer::getExpectedInharmonicity (double f)
{
    return (f > 100 ? exp(-15.45 + 1.354*log(f)) : 0.000099575);
}


//-----------------------------------------------------------------------------
//                      Estimate inharmonicity
//-----------------------------------------------------------------------------

//-----------------------------------------------------------------------------
//                      Estimate inharmonicity
//-----------------------------------------------------------------------------

///////////////////////////////////////////////////////////////////////////////
/// \brief Estimate the inharmonicity B
///
/// V2 (cahier des charges 1.3): estimation de B par touche avec
///   - balayage grossier (conservé, pas de 3 % autour de B attendu),
///   - optimisation fine (recherche par section dorée sur ln B),
///   - pondération des partiels par leur SNR local (au lieu du poids égal).
///
/// Le SNR d'un partiel est estimé comme le rapport entre le maximum local
/// du spectre dans une fenêtre de +/- R/2 autour du partiel et la médiane
/// du spectre dans la même fenêtre. Un partiel de SNR < 1 reçoit un poids
/// quasi nul ; un partiel de SNR élevé reçoit un poids proche de 1.
/// Le poids est w_n = SNR_n / (SNR_n + 1) (soft-threshold).
///
/// \param fftData : FFT originale (non logarithmique)
/// \param spectrum : Spectre binned logarithmiquement
/// \param f : Estimation préalable de la fréquence fondamentale
/// \return Coefficient d'inharmonicité B (sans dimension)
///////////////////////////////////////////////////////////////////////////////

double FFTAnalyzer::estimateInharmonicity(FFTDataPointer fftData, SpectrumType& spectrum, double f)
{
    // FFTAnalyzer est réutilisé pour plusieurs touches : aucun état de
    // superposition ne doit survivre au changement de touche.
    mOptimalSuperposition.clear();
    mOptimalSuperpositionPartials = 0;

    // do not evaluate inharmonicity if parameters are invalid
    if (spectrum.size() == 0 or f < 20) return 0;

    // do not evaluate inharmonicity in the very high treble (top octave)
    // because this is usually very unreliable
    if (f > 2250) return 0;

    // for frequencies above 1kHz only f1 and f2 are taken into account
    // and the inharmonicity B is calculated directly from their ratio.
    if (f > 1000)
    {
        double f2 = findAccuratePeakFrequency(fftData, 2.0174 * f, 15);
        double z = f2 * f2 / f / f;
        if (z > 4.4 or z < 4) return 0;
        double B = (4 - z) / (z - 16);
        LogV("FFTAnalyzer: treble: B = %f", B);
        return B;
    }

    // In the frequency range from 26 Hz to 1kHz the inharmonicity is computed
    // by superposition of N higher partials and searching for the lowest
    // Renyi entropy of the superposition.

    // Define the number of partials taken into account.
    int N = MathTools::roundToInteger(4 * (8 - log(f)));

    double B = 0;               // Inharmonicity to be determined
    double Hmin = 1E100;        // Initial Renyi entropy very high
    const int R = 80;           // width of the observation window in cents

    // Calling this function gives a first rough estimate of the inharmonicty
    double expected_B = getExpectedInharmonicity(f);
    LogV("FFTAnalyzer: expected B = %f", expected_B);

    // --------------------------------------------------------------------
    // V2 (1.3): helper local qui construit la superposition pondérée par SNR
    // pour un B donné. Retourne aussi l'entropie de Renyi et le nombre de
    // partiels effectivement utilisés (poids > 0.05).
    // --------------------------------------------------------------------
    auto buildWeightedSuperposition =
        [&spectrum, f, N, R](double scan_B, double& Hout, int& nUsed) -> SpectrumType
        {
            SpectrumType superposition(R, 0);
            double totalWeight = 0.0;
            nUsed = 0;

            for (int n = 1; n <= N; ++n)
            {
                double fn = n * f * sqrt((1 + scan_B * n * n) / (1 + scan_B));
                double mn = Key::FrequencyToRealIndex(fn);
                if (mn - R / 2 <= 0 or mn + R / 2 >= Key::NumberOfBins) continue;

                SpectrumType partialspectrum(R, 0);
                for (int r = 0; r < R; ++r)
                {
                    int m = static_cast<int>(mn + r - R / 2);
                    EptAssert(m >= 0 and m < Key::NumberOfBins, "m invalid");
                    partialspectrum[r] = pow(spectrum[m], 2);
                }

                // SNR local : max / médiane (estimateur robuste du bruit).
                double maxVal = 0.0;
                for (double v : partialspectrum) if (v > maxVal) maxVal = v;
                SpectrumType sorted = partialspectrum;
                std::sort(sorted.begin(), sorted.end());
                double median = sorted[sorted.size() / 2];
                double snr = (median > 0.0) ? (maxVal / median) : 0.0;

                double w = snr / (snr + 1.0);

                MathTools::normalize(partialspectrum);
                for (int r = 0; r < R; ++r) superposition[r] += w * partialspectrum[r];
                totalWeight += w;
                if (w > 0.05) nUsed++;
            }

            if (totalWeight <= 0.0)
            {
                Hout = 1E100;
                return superposition;
            }

            MathTools::normalize(superposition);
            Hout = MathTools::computeRenyiEntropy(superposition, 0.1);
            return superposition;
        };

    // --------------------------------------------------------------------
    // Étape 1 — balayage grossier (conservé, pas de 3 %)
    // --------------------------------------------------------------------
    // Ancien code (conservé pour référence) :
    // mOptimalSuperposition.clear();
    // for (double scan_B = expected_B/5; scan_B <= expected_B*5; scan_B*=1.03)
    // {
    //     SpectrumType superposition(R,0);
    //     for (int n=1; n<=N; ++n)
    //     {
    //         double fn = n*f*sqrt((1+scan_B*n*n)/(1+scan_B));
    //         double mn = Key::FrequencyToRealIndex(fn);
    //         SpectrumType partialspectrum(R,0);
    //         if (mn-R/2>0 and mn+R/2<NumberOfBins)
    //         {
    //             for (int r=0; r<R; r++)
    //             {
    //                 int m = static_cast<int>(mn+r-R/2);
    //                 EptAssert (m>=0 and m<NumberOfBins,"m invalid");
    //                 partialspectrum[r]=pow(spectrum[m],2);
    //             }
    //             MathTools::normalize(partialspectrum);
    //             for (int r=0; r<R; r++) superposition[r]+=partialspectrum[r];
    //         }
    //     }
    //
    //     MathTools::normalize(superposition);
    //     double H = MathTools::computeRenyiEntropy(superposition,0.1);
    //     if (fabs(H)<Hmin)
    //     {
    //         Hmin=H;
    //         B=scan_B;
    //         mOptimalSuperposition = superposition;
    //         Write("7-find-inharmonicity.dat",superposition);
    //     }
    // }

    double Bcoarse = expected_B;
    double Hcoarse = 1E100;
    SpectrumType bestSuperposition;
    int bestNUsed = 0;

    for (double scan_B = expected_B / 5; scan_B <= expected_B * 5; scan_B *= 1.03)
    {
        double H = 1E100;
        int nUsed = 0;
        SpectrumType sup = buildWeightedSuperposition(scan_B, H, nUsed);
        if (H < Hcoarse)
        {
            Hcoarse = H;
            Bcoarse = scan_B;
            bestSuperposition = std::move(sup);
            bestNUsed = nUsed;
        }
    }

    LogV("FFTAnalyzer: coarse B = %f (H = %f, nUsed = %d)", Bcoarse, Hcoarse, bestNUsed);

    // --------------------------------------------------------------------
    // Étape 2 — optimisation fine (section dorée sur ln B)
    // --------------------------------------------------------------------
    // Ancien code (pas d'étape fine dans la version d'origine) :
    // LogV("FFTAnalyzer: finished estimating inharmonicity: B = %f", B);
    // return B;

    const double invPhi = 0.6180339887498949;  // 1/phi
    double xLo = std::log(Bcoarse / 1.03);
    double xHi = std::log(Bcoarse * 1.03);
    if (!(xHi > xLo))
    {
        B = Bcoarse;
        mOptimalSuperposition = std::move(bestSuperposition);
    }
    else
    {
        double x1 = xHi - invPhi * (xHi - xLo);
        double x2 = xLo + invPhi * (xHi - xLo);
        auto eval = [&](double x, double& H, int& nUsed) -> SpectrumType
            {
                return buildWeightedSuperposition(std::exp(x), H, nUsed);
            };

        double H1 = 1E100, H2 = 1E100;
        int n1 = 0, n2 = 0;
        SpectrumType s1 = eval(x1, H1, n1);
        SpectrumType s2 = eval(x2, H2, n2);

        const int maxIter = 24;
        const double tol = 1E-4;
        for (int it = 0; it < maxIter and (xHi - xLo) > tol; ++it)
        {
            if (H1 < H2)
            {
                xHi = x2;
                x2 = x1; H2 = H1; n2 = n1; s2 = std::move(s1);
                x1 = xHi - invPhi * (xHi - xLo);
                s1 = eval(x1, H1, n1);
            }
            else
            {
                xLo = x1;
                x1 = x2; H1 = H2; n1 = n2; s1 = std::move(s2);
                x2 = xLo + invPhi * (xHi - xLo);
                s2 = eval(x2, H2, n2);
            }
        }

        if (H1 < H2)
        {
            B = std::exp(x1);
            mOptimalSuperposition = std::move(s1);
            bestNUsed = n1;
            Hmin = H1;
        }
        else
        {
            B = std::exp(x2);
            mOptimalSuperposition = std::move(s2);
            bestNUsed = n2;
            Hmin = H2;
        }
    }

    LogV("FFTAnalyzer: fine B = %f (H = %f, nUsed = %d)", B, Hmin, bestNUsed);
    mOptimalSuperpositionPartials = bestNUsed;

#if CONFIG_ENABLE_XMGRACE
    Write("7-find-inharmonicity.dat", mOptimalSuperposition);
#endif  // CONFIG_ENABLE_XMGRACE

    return B;
}


//-----------------------------------------------------------------------------
//                  estimate quality of the recorded sound
//-----------------------------------------------------------------------------

///////////////////////////////////////////////////////////////////////////////
/// \brief Estimate the quality of the recorded signal
///
/// This function estimates the quality of the recorded sound. As a criterion
/// for the quality we consider the coincidence of the partial series with
/// the theoretical formula fn=f1*n*sqrt((1+B*n*n)/(1+B)). To this end we
/// analyze the optimal superposition of all partials according to this
/// formula. This is essentially what the tuning indicator shows in its
/// window.
/// \return Quality between 0 and 1
///////////////////////////////////////////////////////////////////////////////

double FFTAnalyzer::estimateQuality ()
{
    // if there is no such data return quality zero
    if (mOptimalSuperposition.size()==0 || mOptimalSuperpositionPartials < 3) return 0;

    // cut the superposition at the edges
    const int cut = static_cast<int>(mOptimalSuperposition.size()/2)-10;
    SpectrumType vec = SpectrumType(mOptimalSuperposition.begin()+cut,
                                    mOptimalSuperposition.end()-cut);

    // Compute the zeroth, first, and second moment of the distribution
    double M0 = MathTools::computeNorm(vec);
    if (M0==0) return 0; // if not normalizable return zero quality
    MathTools::normalize(vec);
    double M1 = MathTools::computeMoment(vec,1);
    double M2 = MathTools::computeMoment(vec,2);

    // Determine the variance from the moments
    double variance = M2-M1*M1;
    // translate heuristicaly in a measure of quality to be displayed.
    // M0 is the fraction of the data that was not cut away.
    // Therefore, the result is expected to be between 0 and 1
    return M0/(1+0.1*pow(variance,1.5));
}


//-----------------------------------------------------------------------------
//              estimate frequency shift of the recorded sound
//-----------------------------------------------------------------------------

///////////////////////////////////////////////////////////////////////////////
/// \brief Estimate the frequency shift
///
/// This function estimates how much the frequency determined by the
/// collapse of the partials deviates from the center. In other words, it
/// returns the deviation (in cent) of the center of mass of the peak shown
/// in the tuning indicator.
/// \return Deviation in cent
///////////////////////////////////////////////////////////////////////////////

double FFTAnalyzer::estimateFrequencyShift()
{
    if (mOptimalSuperpositionPartials < 3 || mOptimalSuperposition.size() < 20)
        return 0.0;

    // cut out a section of 20 cents
    size_t start = mOptimalSuperposition.size()/2-10;
    size_t stop  = mOptimalSuperposition.size()/2+10;
    if (start>=stop or stop>mOptimalSuperposition.size()) return 0.0;
    SpectrumType vec = SpectrumType(mOptimalSuperposition.begin()+start,
                                    mOptimalSuperposition.begin()+stop);

    // La fenêtre contient les bins 0..19 : son centre est 9,5.
    double shift = MathTools::computeMoment(vec, 1) - 9.5;
    if (!std::isfinite(shift)) return 0.0;
    if (shift > 10.0) shift = 10.0;
    if (shift < -10.0) shift = -10.0;
    return shift;
}


//-----------------------------------------------------------------------------
//      Identify peaks of the spectrum for given inharmonicity
//-----------------------------------------------------------------------------

///////////////////////////////////////////////////////////////////////////////
/// \brief Identify the peaks in the spectrum
/// \param fftData : Original (non-logarithmic) FFT data
/// \param spectrum : Converted (logarithmically organized) spectrum
/// \param f : Supposed fundamental frequency
/// \param B : Supposed inharmonicity parameter
/// \return List of peaks
///////////////////////////////////////////////////////////////////////////////

FFTAnalyzer::PeakListType FFTAnalyzer::identifyPeaks (FFTDataPointer fftData,
                                                      const SpectrumType &spectrum,
                                                      const double f, const double B)
{
    // Define the number of peaks to be analyzed depending on the frequency
    const int MaxNumberOfPeaks = 50;
    int N = std::min(MaxNumberOfPeaks, static_cast<int>(10000.0/f));   // number of peaks

    // Define the usual inhamonicity formula
    auto InharmonicPartial = [] (double f, int n, double B) { return f*n*sqrt((1+B*n*n)/(1+B)); };

    PeakListType peaks;
    for (int n=1; n<=N; ++n)
    {
        // Compute the frequency where the peak should be
        double fn = InharmonicPartial(f,n,B);

        // Locate it in the logarithmically organized spectrum in a window of +/- 20 cents
        int m = locatePeak (spectrum, Key::FrequencyToIndex(fn), 20);

        // If succesful refine the search by looking for the maximum in the original FFT
        if (m>0)
        {
            double f = Key::IndexToFrequency(m);
            double fc = findAccuratePeakFrequency(fftData, f);
            // Append the refined value to the list of peaks
            peaks[fc]=spectrum[m];
        }
    }
    return peaks;
}


//-----------------------------------------------------------------------------
//	   Write function for development purposes, not active in the release
//-----------------------------------------------------------------------------

void FFTAnalyzer::Write(std::string filename, SpectrumType &v)
{
#if CONFIG_ENABLE_XMGRACE
    std::ofstream os(filename);
    for (uint m=0; m<v.size(); ++m)
    {
        if (v.size() != static_cast<size_t>(NumberOfBins)) os << m << "\t" << v[m] << std::endl;
        else os << Key::IndexToFrequency(m) << "\t" << v[m] << std::endl;
    }
    os.close();
#else
    (void)filename; (void)v; // suppress warnings
#endif // CONFIG_ENABLE_XMGRACE
}



void FFTAnalyzer::Write(std::string filename, FFTComplexVector &v)
{
#if CONFIG_ENABLE_XMGRACE
    std::ofstream os(filename);
    for (uint m=0; m<v.size(); ++m)
    {
        os << m << "\t" << v[m].real() << std::endl;
    }
    os << "&" << std::endl;
    for (uint m=0; m<v.size(); ++m)
    {
        os << m << "\t" << v[m].imag() << std::endl;
    }
    os.close();
#else
    (void)filename; (void)v; // suppress warnings
#endif // CONFIG_ENABLE_XMGRACE
}



void FFTAnalyzer::WritePeaks(std::string filename, SpectrumType &v,PeakListType &peaks)
{
#if CONFIG_ENABLE_XMGRACE
    std::ofstream os(filename);
    os << "@g0 type logxy" << std::endl;
    os << "# logspec / peaks according to F&B / peaks in the list" << std::endl;
    for (int m=0; m<Key::NumberOfBins; ++m) if (v[m]>1E-100) os << Key::IndexToFrequency(m) << "\t" << v[m] << std::endl;
    os << "&" << std::endl;
//    for (int n=1; n<=N; ++n)
//    {
//        double fn = InharmonicPartial(F,n,B);
//        os << fn-0.00001 << tab << 1E-10 << std::endl;
//        os << fn << tab << 1 << std::endl;
//        os << fn+0.00001 << tab << 1E-10 << std::endl;
//    }
//    os << "&" << std::endl;
    for (auto p:peaks)
    {
        double fn = Key::IndexToFrequency(p.first);
        os << fn-0.00001 << '\t' << 1E-9 << std::endl;
        os << fn << '\t' << p.second << std::endl;
        os << fn+0.00001 << '\t' << 1E-9 << std::endl;
    }
#else
    (void)filename; (void)peaks; (void)v;  // suppress warnings
#endif  // CONFIG_ENABLE_XMGRACE
}
