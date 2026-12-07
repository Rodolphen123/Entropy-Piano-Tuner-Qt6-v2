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
 //                   Contrôle visuel de la prise et API d'overlay générique
 //                   (Onglet Enregistrement) (Sous-CDC 1.11)
 //                    Created: 2026-12-06
 //=============================================================================


#ifndef RECORDINGTAKECHECKER_H
#define RECORDINGTAKECHECKER_H

#include <QMap>
#include <QString>
#include <QStringList>
#include "core/piano/piano.h"

class RecordingTakeChecker
{
public:
    enum class Severity {
        Ok = 0,
        Warning = 1,
        Critical = 2
    };

    struct KeyCheckResult {
        Severity severity = Severity::Ok;
        QStringList reasons; // Triées par gravité décroissante (Critique puis Avertissement)
    };

    struct Thresholds {
        double qualityCritical = 0.15;
        double qualityWarning = 0.25;
        int maxQualityCheckSemitones = 7;
        double deltaBCritical = 0.45;
        double deltaBWarning = 0.25;
        int maxInharmonicityCheckSemitones = 17;
        double highResDiff = 0.30;
    };

    static Thresholds loadThresholdsFromSettings();
    static QMap<int, KeyCheckResult> evaluate(const Piano& piano, const Thresholds& thresholds);
};

#endif // RECORDINGTAKECHECKER_H
