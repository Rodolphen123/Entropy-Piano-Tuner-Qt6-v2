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


#include "takecheckerwidget.h"
#include <QHBoxLayout>
#include <QSettings>
#include "core/messages/messageprojectfile.h"
#include "keyboard/keyboardgraphicsview.h"
#include "recordingtakechecker.h"

TakeCheckerWidget::TakeCheckerWidget(QWidget* parent)
    : QWidget(parent)
{
    QHBoxLayout* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);

    mCheckButton = new QPushButton(tr("Contrôler la prise"), this);
    mCheckButton->setCheckable(true);
    mCheckButton->setWhatsThis(tr("Vérifie la cohérence des touches enregistrées et signale les anomalies sur le clavier."));
    layout->addWidget(mCheckButton);

    mSummaryLabel = new QLabel(this);
    mSummaryLabel->setVisible(false);
    layout->addWidget(mSummaryLabel);

    connect(mCheckButton, &QPushButton::toggled, this, &TakeCheckerWidget::onButtonToggled);

    applyDefaultCheckState();
}

void TakeCheckerWidget::setKeyboardView(KeyboardGraphicsView* view)
{
    mKeyboardView = view;
    refreshCheck();
}

void TakeCheckerWidget::setPiano(const Piano* piano)
{
    mPiano = piano;
    refreshCheck();
}

void TakeCheckerWidget::onModeChanged(OperationMode mode)
{
    mCurrentMode = mode;
    refreshCheck();
}

void TakeCheckerWidget::applyDefaultCheckState()
{
    QSettings settings;
    const bool defaultChecked = settings.value("ui/diagnostics/showTakeChecker", false).toBool();
    mCheckButton->setChecked(defaultChecked);
}

void TakeCheckerWidget::onButtonToggled(bool checked)
{
    Q_UNUSED(checked);
    refreshCheck();
}

void TakeCheckerWidget::handleMessage(MessagePtr m)
{
    switch (m->getType()) {
    case Message::MSG_PROJECT_FILE: {
        auto mpf = std::static_pointer_cast<MessageProjectFile>(m);
        mPiano = &mpf->getPiano();
        if (mKeyboardView) {
            mKeyboardView->clearKeyOverlays("take_checker");
        }
        applyDefaultCheckState();
        refreshCheck();
        break;
    }
    case Message::MSG_CLEAR_RECORDING:
        if (mKeyboardView) {
            mKeyboardView->clearKeyOverlays("take_checker");
        }
        mSummaryLabel->clear();
        mSummaryLabel->setVisible(false);
        break;
    case Message::MSG_KEY_DATA_CHANGED:
    case Message::MSG_FINAL_KEY:
        if (mCheckButton->isChecked() && mCurrentMode == MODE_RECORDING) {
            refreshCheck();
        }
        break;
    default:
        break;
    }
}

void TakeCheckerWidget::refreshCheck()
{
    const bool activeInRecording = mCheckButton->isChecked() && (mCurrentMode == MODE_RECORDING);

    if (!activeInRecording || !mPiano || !mKeyboardView) {
        if (mKeyboardView) {
            mKeyboardView->clearKeyOverlays("take_checker");
        }
        mSummaryLabel->setVisible(false);
        return;
    }

    const auto thresholds = RecordingTakeChecker::loadThresholdsFromSettings();
    const auto results = RecordingTakeChecker::evaluate(*mPiano, thresholds);

    int criticalCount = 0;
    int warningCount = 0;
    QMap<int, KeyboardGraphicsView::KeyOverlay> overlays;

    for (auto it = results.constBegin(); it != results.constEnd(); ++it) {
        const auto& res = it.value();
        KeyboardGraphicsView::KeyOverlay ov;
        ov.showAlertBadge = true;

        QString header;
        if (res.severity == RecordingTakeChecker::Severity::Critical) {
            ++criticalCount;
            ov.borderColor = QColor("#D32F2F");
            header = tr("— Contrôle de la prise : À rescanner —");
        }
        else {
            ++warningCount;
            ov.borderColor = QColor("#F57C00");
            header = tr("— Contrôle de la prise : À vérifier —");
        }

        QStringList lines;
        lines << header;
        for (const QString& r : res.reasons) {
            lines << QString("• %1").arg(r);
        }
        ov.extraToolTip = lines.join("\n");
        overlays.insert(it.key(), ov);
    }

    mKeyboardView->setKeyOverlays("take_checker", overlays);

    if (criticalCount == 0 && warningCount == 0) {
        mSummaryLabel->setText(tr("Prise conforme"));
    }
    else {
        mSummaryLabel->setText(tr("%1 à rescanner, %2 à vérifier")
            .arg(criticalCount)
            .arg(warningCount));
    }
    mSummaryLabel->setVisible(true);
}
