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


#include "messageentropyupdate.h"

MessageEntropyUpdate::MessageEntropyUpdate(double hRecMoteur,
    double hCourbeMoteur,
    double hRecCommun,
    double hCourbeCommun,
    bool commonAvailable, bool preparing, bool failed,
    double rBreak, bool breakAvailable, double objective, double selectionLambda,
    bool objectiveAvailable) :
    Message(Message::MSG_ENTROPY_UPDATE),
    mHRecMoteur(hRecMoteur),
    mHCourbeMoteur(hCourbeMoteur),
    mHRecCommun(hRecCommun),
    mHCourbeCommun(hCourbeCommun),
    mCommonAvailable(commonAvailable),
    mPreparing(preparing),
    mFailed(failed),
    mRBreak(rBreak),
    mBreakAvailable(breakAvailable),
    mObjective(objective),
    mSelectionLambda(selectionLambda),
    mObjectiveAvailable(objectiveAvailable)
{
}
