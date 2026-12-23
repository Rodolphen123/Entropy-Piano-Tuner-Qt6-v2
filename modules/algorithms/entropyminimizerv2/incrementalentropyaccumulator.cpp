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
//     Accumulateur d'entropie incrémental et spectres creux (Lots 3.1 / 3.2)
//     Créé le : 17/12/2026
//=============================================================================

 
 #include "incrementalentropyaccumulator.h"

#include <algorithm>
#include <cmath>

#include "auditorypreprocessing.h"
#include "core/system/eptexception.h"
#include "core/system/log.h"

namespace entropyminimizerv2
{

SparseSpectrum KeyShiftBank::makeSparse(const Key::SpectrumType& dense)
{
    constexpr double epsilon = 1e-15;
    SparseSpectrum sparse;
    for (size_t i = 0; i < dense.size(); ++i)
    {
        if (dense[i] > epsilon)
        {
            sparse.bins.push_back(static_cast<int>(i));
            sparse.values.push_back(dense[i]);
        }
    }
    // Preserve each shifted spectrum's original mass. SPLA intentionally does
    // not renormalize per key; the dense H_moteur path normalizes only the
    // final superposition, so per-key normalization here changes the objective.
    return sparse;
}

bool KeyShiftBank::build(const std::vector<const Key::SpectrumType*>& sources,
    const std::vector<double>& recordedPitches, double scale, double maxBassWidth)
{
    if (sources.empty() || sources.size() != recordedPitches.size()) return false;
    for (const auto* source : sources)
        if (!source || source->size() != static_cast<size_t>(Key::NumberOfBins)) return false;

    mSources = sources;
    mMollifierWidths = AuditoryPreprocessing::computeMollifierWidths(scale, maxBassWidth);
    mBank.clear();
    mPhases.clear();
    mBank.resize(sources.size());
    mPhases.resize(sources.size());

    for (size_t k = 0; k < sources.size(); ++k)
    {
        for (int r = 0; r < 10; ++r)
        {
            double phi = 0.1 * r - recordedPitches[k];
            phi -= std::floor(phi);
            if (phi >= 1.0 - 1e-12) phi = 0.0;
            mPhases[k][r] = phi;
            const auto dense = AuditoryPreprocessing::computeShiftedMollifiedSpectrumWithWidths(
                *sources[k], 0, phi, mMollifierWidths);
            mBank[k][r] = makeSparse(dense);
        }
    }
    return true;
}

const SparseSpectrum& KeyShiftBank::spectrumForPhase(int key, int phase) const
{
    EptAssert(key >= 0 && key < static_cast<int>(mBank.size()), "KeyShiftBank key out of range");
    const int r = (phase % 10 + 10) % 10;
    return mBank[static_cast<size_t>(key)][static_cast<size_t>(r)];
}

const SparseSpectrum& KeyShiftBank::spectrumForPitch(int key, double pitch, double recordedPitch,
    int& integerShift) const
{
    EptAssert(key >= 0 && key < static_cast<int>(mBank.size()), "KeyShiftBank key out of range");
    const double delta = pitch - recordedPitch;
    const long long gridPitch = std::llround(pitch * 10.0);
    if (std::abs(pitch - 0.1 * static_cast<double>(gridPitch)) < 1e-8)
    {
        const int phase = static_cast<int>((gridPitch % 10 + 10) % 10);
        const double phi = mPhases[static_cast<size_t>(key)][static_cast<size_t>(phase)];
        integerShift = static_cast<int>(std::llround(delta - phi));
        return mBank[static_cast<size_t>(key)][static_cast<size_t>(phase)];
    }

    integerShift = static_cast<int>(std::floor(delta));
    double phi = delta - integerShift;
    if (phi >= 1.0 - 1e-12) { ++integerShift; phi = 0.0; }
    if (phi < 1e-12) phi = 0.0;
    const auto dense = AuditoryPreprocessing::computeShiftedMollifiedSpectrumWithWidths(
        *mSources[static_cast<size_t>(key)], 0, phi, mMollifierWidths);
    mScratchSparse = makeSparse(dense);
    return mScratchSparse;
}

void IncrementalEntropyAccumulator::initialize(int numberOfBins, int lowerCutoff, int upperCutoff)
{
    mAccumulator.assign(static_cast<size_t>(numberOfBins), 0.0);
    mLowerCutoff = lowerCutoff;
    mUpperCutoff = upperCutoff;
    mS = 0.0;
    mT = 0.0;
}

void IncrementalEntropyAccumulator::clear()
{
    std::fill(mAccumulator.begin(), mAccumulator.end(), 0.0);
    mS = 0.0;
    mT = 0.0;
}

double IncrementalEntropyAccumulator::xLogX(double x)
{
    return x > 0.0 ? x * std::log(x) : 0.0;
}

bool IncrementalEntropyAccumulator::inRange(int targetBin) const
{
    return targetBin > mLowerCutoff && targetBin < mUpperCutoff
        && targetBin >= 0 && targetBin < static_cast<int>(mAccumulator.size());
}

void IncrementalEntropyAccumulator::add(const SparseSpectrum& spectrum, int integerShift, double factor)
{
    EptAssert(spectrum.bins.size() == spectrum.values.size(), "Malformed sparse spectrum");
    for (size_t i = 0; i < spectrum.bins.size(); ++i)
    {
        const int target = spectrum.bins[i] + integerShift;
        if (!inRange(target)) continue;
        const double oldValue = mAccumulator[static_cast<size_t>(target)];
        double newValue = oldValue + factor * spectrum.values[i];
        if (newValue < 0.0 && newValue > -1e-10) newValue = 0.0;
        EptAssert(newValue >= 0.0, "negative intensities are inconsistent");
        mS += newValue - oldValue;
        mT += xLogX(newValue) - xLogX(oldValue);
        mAccumulator[static_cast<size_t>(target)] = newValue;
    }
}

void IncrementalEntropyAccumulator::remove(const SparseSpectrum& spectrum, int integerShift)
{
    add(spectrum, integerShift, -1.0);
}

double IncrementalEntropyAccumulator::evaluateAddition(
    const SparseSpectrum& spectrum, int integerShift) const
{
    double dS = 0.0;
    double dT = 0.0;
    for (size_t i = 0; i < spectrum.bins.size(); ++i)
    {
        const int target = spectrum.bins[i] + integerShift;
        if (!inRange(target)) continue;
        const double oldValue = mAccumulator[static_cast<size_t>(target)];
        const double newValue = oldValue + spectrum.values[i];
        dS += spectrum.values[i];
        dT += xLogX(newValue) - xLogX(oldValue);
    }
    const double total = mS + dS;
    if (total <= 0.0) return 0.0;
    return std::log(total) - (mT + dT) / total;
}

double IncrementalEntropyAccumulator::entropy() const
{
    return mS > 0.0 ? std::log(mS) - mT / mS : 0.0;
}

IncrementalEntropyAccumulator::DriftMetrics IncrementalEntropyAccumulator::rebuild(const KeyShiftBank& bank,
    const std::vector<double>& pitches, const std::vector<double>& recordedPitches)
{
    const std::vector<double> previous = mAccumulator;
    const double previousT = mT;
    clear();
    EptAssert(pitches.size() == recordedPitches.size()
        && pitches.size() == static_cast<size_t>(bank.numberOfKeys()), "Mismatched accumulator rebuild inputs");
    for (int k = 0; k < bank.numberOfKeys(); ++k)
    {
        int q = 0;
        const auto& sparse = bank.spectrumForPitch(k, pitches[static_cast<size_t>(k)],
            recordedPitches[static_cast<size_t>(k)], q);
        add(sparse, q);
    }
    DriftMetrics metrics;
    for (size_t i = 0; i < mAccumulator.size(); ++i)
        metrics.maxBinError = std::max(metrics.maxBinError,
            std::abs(previous[i] - mAccumulator[i]));
    metrics.absoluteTError = std::abs(previousT - mT);
    metrics.relativeTAvailable = std::abs(previousT) > 1e-12;
    if (metrics.relativeTAvailable)
        metrics.relativeTError = metrics.absoluteTError / std::abs(previousT);
    return metrics;
}

} // namespace entropyminimizerv2
