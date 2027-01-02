 /* Copyright 2016 Haye Hinrichsen, Christoph Wick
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

#ifndef ENTROPYMINIMIZERV2_H
#define ENTROPYMINIMIZERV2_H

#include "core/calculation/algorithmplugin.h"
#include "incrementalentropyaccumulator.h"
#include "curvaturetransitions.h"
#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <string>

/// Namespace for all entropy minimizer components
ALGORITHM_H_START(entropyminimizerv2)

///////////////////////////////////////////////////////////////////////////////
/// \brief Iterative entropy minimization algorithm
///
/// This class is at the center of the entropy piano tuner, i.e. it carries
/// out the actual tuning procedure.
///
/// The incremental entropy accumulator stores the spectrum sum and its two
/// sufficient statistics. Sparse key spectra allow pitch trials to update
/// only the bins affected by the modified key.
///////////////////////////////////////////////////////////////////////////////


class EntropyMinimizer : public Algorithm, public MessageListener
{
public:
    EntropyMinimizer(const Piano &piano, const AlgorithmFactoryDescription &desciption);
    ~EntropyMinimizer(){};

protected:
    virtual void handleMessage(MessagePtr m) override final;
    void algorithmWorkerFunction() override final;

private:
    // Live parameters are used only to publish the entropy output to Info.
    SingleAlgorithmParametersPtr mDisplayParameters;
    bool performAuditoryPreprocessing();

    void ComputeInitialTuningCurve (bool updateDisplay = true);
    void minimizeEntropy ();
    void minimizeEntropyDeterministic();

    struct SearchSweepTrace
    {
        std::string context;
        double lambda, scale, radius, maxMove;
        int key;
        double from, to, h, r;
    };

    struct CandidateResult
    {
        struct ConstructionStage
        {
            std::string id;
            int activeKeyCount = 0;
            double entropyBefore = 0.0;
            double entropyAfter = 0.0;
            double curvatureBefore = 0.0;
            double curvatureAfter = 0.0;
            double elapsedSeconds = 0.0;
            bool completed = false;
            std::vector<double> lambdaPasses;
        };

        std::string id;
        std::string sourceId;
        std::string method;
        std::string sweepOrder;
        double optimizationLambda = 0.0;
        std::vector<double> pitches;
        std::vector<double> seedPitches;
        std::vector<int> constructionOrder;
        std::vector<ConstructionStage> constructionStages;
        double initialEntropy = 0.0;
        double entropy = 0.0;
        double commonEntropy = 0.0;
        double curvature = 0.0;
        double objective = 0.0;
        double constructionSeconds = 0.0;
        double elapsedSeconds = 0.0;
        bool evaluated = false;
        bool completed = false;
        std::vector<double> lambdaPasses;
        std::vector<double> mollifierScalesByPass;
        std::vector<double> entropyByPass;
        std::vector<double> curvatureByPass;
    };

    int bassAnchorEnd() const;
    double bassAnchorWeight() const;
    double computeBassAnchorPenalty(const std::vector<double>& pitches,
        const std::vector<unsigned char>& active) const;
    double computeObjective(double h, double r, double lambda,
        const std::vector<double>& pitches, const std::vector<unsigned char>& active) const;
    CurvatureTransitions curvatureTransitions(int breakKey) const;
    double computeCurvaturePenalty(const std::vector<double>& pitches,
        const std::vector<unsigned char>& active) const;
    void rebuildAccumulatorFor(const std::vector<double>& pitches,
        const std::vector<unsigned char>& active);
    bool optimizePass(std::vector<double>& pitches,
        const std::vector<unsigned char>& active, double lambda, double windowCents,
        double mollifierScale, int maxNoGainCycles,
        std::chrono::steady_clock::time_point deadline,
        double& entropy, double& curvature,
        const std::function<void()>& progressTick = {},
        bool coordinatesOnly = false, int sweepOrder = 1, int maxSweeps = 0,
        double coordinateStep = 0.1, const std::vector<unsigned char>* fixed = nullptr);
    bool runCandidateComparison(std::vector<CandidateResult>& candidates,
        const std::vector<const Key::SpectrumType*>& bankSources,
        double mollifierScale, double maxBassWidth, double windowCents,
        int maxNoGainCycles, std::chrono::steady_clock::time_point deadline,
        const std::function<void()>& progressTick);
    bool generateCandidateSeeds(std::vector<CandidateResult>& candidates,
        std::chrono::steady_clock::time_point deadline,
        const std::function<void()>& progressTick = {});
    bool computeLeastSquaresCandidate(CandidateResult& candidate,
        std::chrono::steady_clock::time_point deadline);
    void writeRunLog(const std::vector<CandidateResult>& candidates,
        const std::string& selectedCandidate, double totalSeconds,
        const std::string& stopStatus, bool commonEntropyAvailable);

    using SpectrumType = Key::SpectrumType;
    using Keys = Keyboard::Keys;
    const int NumberOfBins = Key::NumberOfBins;


private:

    /// Convert frequency to array index in cent spacing
    static double ftom (double f) { return Key::FrequencyToRealIndex(f); }
    /// Convert array index in cent spacing to frequency in Hz
    static double mtof (int m)    { return Key::IndexToFrequency(m); }

    void updateTuningcurve (int keynumber);
    void updateTuningcurve ();
    void updateTuningcurve (const std::vector<double>& pitches);
    void clear();
    void addToAccumulator (int keynumber, double pitch, double intensity);
    void modifySpectralComponent (int key, double pitch);
    void setAllSpectralComponents();
    void addReferenceSpectrum (double intensity);
    double getTolerance (int keynumber);
    void freezeSearchInputs();
    int searchBreakKey() const;

    double computeEntropy();

private:
    // Data fixed for the duration of a search. Filled after preprocessing.
    struct FrozenSearchInputs
    {
        std::vector<double> tolerances;
        std::vector<double> equalTemperamentBins;
        int bassKeys = 0;
        int breakKey = 0;
        int firstTransition = 0;
        int secondTransition = 0;
        double anchorWeight = 0.0;
        double breakAttenuation = 0.1;
        std::string transitionMode;
    };
    std::unique_ptr<const FrozenSearchInputs> mFrozenSearchInputs;

    // Mutable numerical state belongs to one search context. Never share it
    // between workers, including the bank's off-grid scratch spectrum.
    struct SearchWorkspace
    {
        KeyShiftBank bank;
        IncrementalEntropyAccumulator accumulator;
        std::vector<double> pitch;
        std::vector<SearchSweepTrace> sweepTrace;
        std::string sweepTraceContext;
    };
    SearchWorkspace mSearch;
    std::vector<double> mRecordedPitches;
    std::vector<double>mInitialPitch;   ///< Vector of initial pitches
    std::vector<double>mBForCurve;      ///< Smoothed inharmonicity, used only for the initial tuning curve (V2 1.3)

    // V2 (2.4): évaluateur d'entropie (H_moteur et H_commun).
    std::vector<Key::SpectrumType> mMoteurSpectra;   // copie locale
    std::vector<Key::SpectrumType> mMoteurSpectraCalculate; // avant mollification, moteur
    std::vector<Key::SpectrumType> mCommunSpectra;   // copie locale
    std::vector<Key::SpectrumType> mCommunSpectraCalculate; // avant mollification, référentiel commun
    SpectrumType mAccumulatorCommun;                  // accumulateur H_commun
    double mH_rec_moteur = 0.0;
    double mH_rec_commun = 0.0;
    double mH_courbe_moteur = 0.0;
    double mH_courbe_commun = 0.0;

    // V2 (2.4): helpers pour H_commun.
    void setAllSpectralComponentsCommun();
    double computeEntropyCommun();

    int mLowerCutoff;                   ///< Lower cutoff for fluctuations
    int mUpperCutoff;                   ///< Upper cutoff for fluctuations
    bool mRecalculateEntropy;           ///< Flag for entropy recalculation (after manual intervention by the user)
    int mRecalculateKey;                ///< Number of manually changed key
    double mRecalculateFrequency;       ///< Frequency of manually changed key
    std::mutex mManualChangeMutex;      ///< Protects the pending manual curve update

    double getRecordedPitchET440(int keynumber);               ///< Get recorded pitch
    double getPitchET440(int keynumber, double f);              ///< Fractional pitch from frequency

protected:
    // only for development:
    void writeAccumulator(std::string filename);
    void writeSpectrum(int k, std::string filename, int pitch=0);
};

ALGORITHM_H_END(EntropyMinimizer)


#endif // ENTROPYMINIMIZERV2_H
