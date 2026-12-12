/*****************************************************************************
 * Copyright 2016 Haye Hinrichsen, Christoph Wick
 *
 * This file is part of Entropy Piano Tuner.
 *
 * Entropy Piano Tuner is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by the
 * Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version.
 *****************************************************************************/

 //=============================================================================
 //                       Message : entropy update (V2 2.4)
 //=============================================================================
 // Copyright 2026 Rodolphe Nesti
 // Based on Entropy Piano Tuner (Copyright 2016 Haye Hinrichsen, Christoph Wick)
 // Created: 2026-11-28

#include "messageentropyupdate.h"

MessageEntropyUpdate::MessageEntropyUpdate(double hRecMoteur,
    double hCourbeMoteur,
    double hRecCommun,
    double hCourbeCommun,
    bool commonAvailable, bool preparing, bool failed) :
    Message(Message::MSG_ENTROPY_UPDATE),
    mHRecMoteur(hRecMoteur),
    mHCourbeMoteur(hCourbeMoteur),
    mHRecCommun(hRecCommun),
    mHCourbeCommun(hCourbeCommun),
    mCommonAvailable(commonAvailable),
    mPreparing(preparing),
    mFailed(failed)
{
}
