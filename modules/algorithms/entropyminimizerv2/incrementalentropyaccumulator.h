#ifndef INCREMENTALENTROPYACCUMULATOR_H
#define INCREMENTALENTROPYACCUMULATOR_H

#include <array>
#include <vector>

#include "core/piano/key.h"

namespace entropyminimizerv2
{

struct SparseSpectrum
{
    std::vector<int> bins;
    std::vector<double> values;
};

class KeyShiftBank
{
public:
    bool build(const std::vector<const Key::SpectrumType*>& sources,
        const std::vector<double>& recordedPitches, double scale, double maxBassWidth);
    const SparseSpectrum& spectrumForPitch(int key, double pitch, double recordedPitch,
        int& integerShift) const;
    const SparseSpectrum& spectrumForPhase(int key, int phase) const;
    int numberOfKeys() const { return static_cast<int>(mBank.size()); }

private:
    static SparseSpectrum makeSparse(const Key::SpectrumType& dense);
    std::vector<std::array<SparseSpectrum, 10>> mBank;
    std::vector<std::array<double, 10>> mPhases;
    std::vector<const Key::SpectrumType*> mSources;
    std::vector<int> mMollifierWidths;
    mutable SparseSpectrum mScratchSparse;
};

class IncrementalEntropyAccumulator
{
public:
    struct DriftMetrics
    {
        double maxBinError = 0.0;
        double absoluteTError = 0.0;
        double relativeTError = 0.0;
        bool relativeTAvailable = false;
    };

    void initialize(int numberOfBins, int lowerCutoff, int upperCutoff);
    void clear();
    void add(const SparseSpectrum& spectrum, int integerShift, double factor = 1.0);
    void remove(const SparseSpectrum& spectrum, int integerShift);
    double evaluateAddition(const SparseSpectrum& spectrum, int integerShift) const;
    double entropy() const;
    DriftMetrics rebuild(const KeyShiftBank& bank, const std::vector<double>& pitches,
        const std::vector<double>& recordedPitches);
    const std::vector<double>& values() const { return mAccumulator; }
    double total() const { return mS; }
    double weightedLogSum() const { return mT; }

private:
    static double xLogX(double x);
    bool inRange(int targetBin) const;
    std::vector<double> mAccumulator;
    int mLowerCutoff = 0;
    int mUpperCutoff = 0;
    double mS = 0.0;
    double mT = 0.0;
};

} // namespace entropyminimizerv2

#endif // INCREMENTALENTROPYACCUMULATOR_H
