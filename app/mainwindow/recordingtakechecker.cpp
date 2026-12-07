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


#include "recordingtakechecker.h"
#include <QSettings>
#include <algorithm>
#include <cmath>
#include <vector>

namespace {
    double computeMedian(std::vector<double> values)
    {
        if (values.empty()) {
            return 0.0;
        }
        std::sort(values.begin(), values.end());
        const size_t n = values.size();
        if (n % 2 != 0) {
            return values[n / 2];
        }
        return 0.5 * (values[n / 2 - 1] + values[n / 2]);
    }

    double computeReferenceB(const Keyboard& keyboard, int keyIndex)
    {
        const int numKeys = keyboard.getNumberOfKeys();
        const int bassKeys = keyboard.getNumberOfBassKeys();
        const bool isBass = (keyIndex < bassKeys);
        const int regStart = isBass ? 0 : bassKeys;
        const int regEnd = isBass ? std::min(bassKeys, numKeys) : numKeys;

        struct Point { int idx; double lnB; };
        std::vector<Point> pts;
        pts.reserve(16);

        int foundLeft = 0;
        for (int j = keyIndex - 1; j >= regStart && foundLeft < 8; --j) {
            const Key& k = keyboard.at(j);
            if (k.isRecorded() && k.getMeasuredInharmonicity() > 0.0) {
                pts.push_back({ j, std::log(k.getMeasuredInharmonicity()) });
                ++foundLeft;
            }
        }
        int foundRight = 0;
        for (int j = keyIndex + 1; j < regEnd && foundRight < 8; ++j) {
            const Key& k = keyboard.at(j);
            if (k.isRecorded() && k.getMeasuredInharmonicity() > 0.0) {
                pts.push_back({ j, std::log(k.getMeasuredInharmonicity()) });
                ++foundRight;
            }
        }

        if (pts.size() < 3) {
            return 0.0;
        }

        std::vector<double> slopes;
        slopes.reserve(pts.size() * (pts.size() - 1) / 2);
        for (size_t a = 0; a < pts.size(); ++a) {
            for (size_t b = a + 1; b < pts.size(); ++b) {
                if (pts[b].idx != pts[a].idx) {
                    slopes.push_back((pts[b].lnB - pts[a].lnB) / static_cast<double>(pts[b].idx - pts[a].idx));
                }
            }
        }
        const double slope = computeMedian(std::move(slopes));

        std::vector<double> intercepts;
        intercepts.reserve(pts.size());
        for (const auto& p : pts) {
            intercepts.push_back(p.lnB - slope * static_cast<double>(p.idx));
        }
        const double intercept = computeMedian(std::move(intercepts));

        return std::exp(intercept + slope * static_cast<double>(keyIndex));
    }
}

RecordingTakeChecker::Thresholds RecordingTakeChecker::loadThresholdsFromSettings()
{
    QSettings settings;
    Thresholds t;
    t.qualityCritical = settings.value("ui/diagnostics/thresholdQualityCritical", 0.15).toDouble();
    t.qualityWarning = settings.value("ui/diagnostics/thresholdQualityWarning", 0.25).toDouble();
    t.maxQualityCheckSemitones = settings.value("ui/diagnostics/maxQualityCheckSemitones", 7).toInt();
    t.deltaBCritical = settings.value("ui/diagnostics/thresholdDeltaBCritical", 0.45).toDouble();
    t.deltaBWarning = settings.value("ui/diagnostics/thresholdDeltaBWarning", 0.25).toDouble();
    t.maxInharmonicityCheckSemitones = settings.value("ui/diagnostics/maxInharmonicityCheckSemitones", 17).toInt();
    t.highResDiff = settings.value("ui/diagnostics/thresholdHighResDiff", 0.30).toDouble();

    // Garde-fous d'inversion Warning / Critical
    if (t.qualityWarning < t.qualityCritical) {
        t.qualityWarning = t.qualityCritical;
    }
    if (t.deltaBWarning > t.deltaBCritical) {
        t.deltaBWarning = t.deltaBCritical;
    }
    return t;
}

QMap<int, RecordingTakeChecker::KeyCheckResult> RecordingTakeChecker::evaluate(
    const Piano& piano, const Thresholds& thresholds)
{
    QMap<int, KeyCheckResult> results;
    const Keyboard& keyboard = piano.getKeyboard();
    const int numKeys = keyboard.getNumberOfKeys();
    const int keyA4 = keyboard.getKeyNumberOfA4();

    const int qualityLimit = keyA4 + thresholds.maxQualityCheckSemitones;
    const int inharmLimit = keyA4 + thresholds.maxInharmonicityCheckSemitones;

    for (int i = 0; i < numKeys; ++i) {
        const Key& key = keyboard.at(i);
        if (!key.isRecorded()) {
            continue;
        }

        QStringList criticalReasons;
        QStringList warningReasons;

        const double q = key.getRecognitionQuality();
        const double bLegacy = key.getMeasuredInharmonicity();
        const double bRef = computeReferenceB(keyboard, i);

        // Critère 1 : Qualité spectrale (uniquement sous A4 + maxQualityCheckSemitones)
        if (i < qualityLimit) {
            if (q < thresholds.qualityCritical) {
                criticalReasons << QObject::tr("Qualité spectrale très faible (%1)")
                    .arg(q, 0, 'f', 2);
            }
            else if (q < thresholds.qualityWarning) {
                warningReasons << QObject::tr("Qualité spectrale moyenne (%1)")
                    .arg(q, 0, 'f', 2);
            }
        }

        // Critère 2 : Cohérence de B legacy
        if (bRef > 0.0 && bLegacy > 0.0) {
            const double signedPct = ((bLegacy - bRef) / bRef) * 100.0;
            const double relDiff = std::abs(bLegacy - bRef) / bRef;
            if (relDiff > thresholds.deltaBCritical) {
                criticalReasons << QObject::tr("B legacy aberrante : %1 (médiane voisines : %2, %3%4 %)")
                    .arg(QString::number(bLegacy, 'e', 2))
                    .arg(QString::number(bRef, 'e', 2))
                    .arg(signedPct >= 0.0 ? "+" : "")
                    .arg(qRound(signedPct));
            }
            else if (relDiff > thresholds.deltaBWarning) {
                warningReasons << QObject::tr("B legacy décalée : %1 (médiane voisines : %2, %3%4 %)")
                    .arg(QString::number(bLegacy, 'e', 2))
                    .arg(QString::number(bRef, 'e', 2))
                    .arg(signedPct >= 0.0 ? "+" : "")
                    .arg(qRound(signedPct));
            }
        }

        // Critère 3 : Présence de B legacy (sous A4 + maxInharmonicityCheckSemitones)
        if (i < inharmLimit && bLegacy <= 0.0) {
            criticalReasons << QObject::tr("Inharmonicité B legacy absente ou nulle");
        }

        // Critère 4 : Diagnostic HighResB (uniquement si candidats présents) ** supprimé
        /*supprimé
        const auto& highResPeaks = key.getHighResPeaks();
        if (!highResPeaks.candidates.empty()) {
            const auto& est = key.getHighResInharmonicityEstimate();
            if (est.identifiable) {
                if (bRef > 0.0 && (std::abs(est.B - bRef) / bRef) > thresholds.deltaBCritical) {
                    const double signedPct = ((est.B - bRef) / bRef) * 100.0;
                    criticalReasons << QObject::tr("B spectral aberrant : %1 (médiane voisines : %2, %3%4 %)")
                        .arg(QString::number(est.B, 'e', 2))
                        .arg(QString::number(bRef, 'e', 2))
                        .arg(signedPct >= 0.0 ? "+" : "")
                        .arg(qRound(signedPct));
                }
                else if (bLegacy > 0.0 && (std::abs(est.B - bLegacy) / bLegacy) > thresholds.highResDiff) {
                    const double signedPct = ((est.B - bLegacy) / bLegacy) * 100.0;
                    warningReasons << QObject::tr("Divergence B spectral / B legacy (%1 vs %2, %3%4 %)")
                        .arg(QString::number(est.B, 'e', 2))
                        .arg(QString::number(bLegacy, 'e', 2))
                        .arg(signedPct >= 0.0 ? "+" : "")
                        .arg(qRound(signedPct));
                }
            }

        }*/

        if (!criticalReasons.isEmpty() || !warningReasons.isEmpty()) {
            KeyCheckResult res;
            res.severity = !criticalReasons.isEmpty() ? Severity::Critical : Severity::Warning;
            res.reasons = criticalReasons + warningReasons;
            results.insert(i, res);
        }
    }

    return results;
}
