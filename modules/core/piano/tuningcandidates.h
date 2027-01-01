#ifndef TUNINGCANDIDATES_H
#define TUNINGCANDIDATES_H

#include <string>
#include <vector>

inline bool isCustomTuningCandidate(const std::string& id)
{
    return id == "custom" || id.compare(0, 7, "custom_") == 0;
}

struct TuningCandidateSummary
{
    std::string id;
    std::string sourceCandidateId;
    std::vector<double> pitches;
    double hMoteur = 0.0;
    double hCommun = 0.0;
    double rBreak = 0.0;
    double objective = 0.0;
    double optimizationLambda = 0.0;
    double selectionLambda = 0.0;
    double upperCutoffHz = 0.0;
    std::vector<double> mollifierScales;
    bool commonEntropyAvailable = false;
    bool objectiveAvailable = true;
    bool similarToAnother = false;
    std::string similarToId;
};

#endif // TUNINGCANDIDATES_H
