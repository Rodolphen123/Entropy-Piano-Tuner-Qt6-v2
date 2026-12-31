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
 //                Message de mise à jour d'entropie (V2 2.4)
 //                Créé le : 28/11/2026
 //=============================================================================


#ifndef MESSAGEENTROPYUPDATE_H
#define MESSAGEENTROPYUPDATE_H

#include "prerequisites.h"
#include "messages/message.h"

///////////////////////////////////////////////////////////////////////////////
/// \brief Message transporting H_rec, H_courbe and ΔH in two referentials.
///////////////////////////////////////////////////////////////////////////////

class EPT_EXTERN MessageEntropyUpdate : public Message
{
public:
    MessageEntropyUpdate(double hRecMoteur,
        double hCourbeMoteur,
        double hRecCommun,
        double hCourbeCommun,
        bool commonAvailable = true,
        bool preparing = false,
        bool failed = false,
        double rBreak = 0.0,
        bool breakAvailable = false,
        double objective = 0.0,
        double selectionLambda = 0.0,
        bool objectiveAvailable = false);

    double getHRecMoteur()    const { return mHRecMoteur; }
    double getHCourbeMoteur() const { return mHCourbeMoteur; }
    double getHRecCommun()    const { return mHRecCommun; }
    double getHCourbeCommun() const { return mHCourbeCommun; }
    bool hasCommonValues() const { return mCommonAvailable; }
    bool isPreparing() const { return mPreparing; }
    bool hasFailed() const { return mFailed; }
    double getRBreak() const { return mRBreak; }
    bool hasBreakValue() const { return mBreakAvailable; }
    double getObjective() const { return mObjective; }
    double getSelectionLambda() const { return mSelectionLambda; }
    bool hasObjective() const { return mObjectiveAvailable; }

    double getDeltaHMoteur()  const { return mHCourbeMoteur - mHRecMoteur; }
    double getDeltaHCommun()  const { return mHCourbeCommun - mHRecCommun; }

private:
    double mHRecMoteur;
    double mHCourbeMoteur;
    double mHRecCommun;
    double mHCourbeCommun;
    bool mCommonAvailable;
    bool mPreparing;
    bool mFailed;
    double mRBreak;
    bool mBreakAvailable;
    double mObjective;
    double mSelectionLambda;
    bool mObjectiveAvailable;
};

typedef std::shared_ptr<MessageEntropyUpdate> MessageEntropyUpdatePtr;

#endif // MESSAGEENTROPYUPDATE_H
