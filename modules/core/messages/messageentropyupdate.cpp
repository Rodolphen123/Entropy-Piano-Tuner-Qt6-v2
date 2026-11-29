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

#include "messageentropyupdate.h"

MessageEntropyUpdate::MessageEntropyUpdate(double hRecMoteur,
    double hCourbeMoteur,
    double hRecCommun,
    double hCourbeCommun,
    bool commonAvailable) :
    Message(Message::MSG_ENTROPY_UPDATE),
    mHRecMoteur(hRecMoteur),
    mHCourbeMoteur(hCourbeMoteur),
    mHRecCommun(hRecCommun),
    mHCourbeCommun(hCourbeCommun),
    mCommonAvailable(commonAvailable)
{
}
