#ifndef TUNINGCANDIDATES_H
#define TUNINGCANDIDATES_H

#include <string>
#include <vector>

struct TuningCandidateSummary
{
    std::string id;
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
    bool similarToAnother = false;
    std::string similarToId;
};

#endif // TUNINGCANDIDATES_H
