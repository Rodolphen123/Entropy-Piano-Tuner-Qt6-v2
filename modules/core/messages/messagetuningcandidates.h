/****************************************************************************
 * Copyright 2016 Haye Hinrichsen, Christoph Wick
 *
 * This file is part of Entropy Piano Tuner.
 *
 * Entropy Piano Tuner is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version.
 ****************************************************************************/

#ifndef MESSAGETUNINGCANDIDATES_H
#define MESSAGETUNINGCANDIDATES_H

#include "message.h"

#include <string>
#include <utility>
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
};

class MessageTuningCandidates : public Message
{
public:
    MessageTuningCandidates(std::vector<TuningCandidateSummary> candidates,
        std::string selectedCandidateId)
        : Message(MSG_TUNING_CANDIDATES),
          mCandidates(std::move(candidates)),
          mSelectedCandidateId(std::move(selectedCandidateId))
    {
    }

    const std::vector<TuningCandidateSummary>& getCandidates() const { return mCandidates; }
    const std::string& getSelectedCandidateId() const { return mSelectedCandidateId; }

private:
    std::vector<TuningCandidateSummary> mCandidates;
    std::string mSelectedCandidateId;
};

class MessageTuningCandidatePreview : public Message
{
public:
    explicit MessageTuningCandidatePreview(std::vector<double> pitches)
        : Message(MSG_TUNING_CANDIDATE_PREVIEW),
          mPitches(std::move(pitches))
    {
    }
    const std::vector<double>& getPitches() const { return mPitches; }

private:
    std::vector<double> mPitches;
};

#endif // MESSAGETUNINGCANDIDATES_H
