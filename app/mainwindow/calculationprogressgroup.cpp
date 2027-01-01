/*****************************************************************************
 * Copyright 2016 Haye Hinrichsen, Christoph Wick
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
 * Entropy Piano Tuner. If not, see http://www.gnu.org/licenses/.
 *****************************************************************************/

//=============================================================================
//                      Calculation progress group
//=============================================================================

#include "calculationprogressgroup.h"
#include "core/messages/messageentropyupdate.h"
#include "core/messages/messageevaluateentropy.h"
#include "core/messages/messagehandler.h"         // pour MessageHandler::send
#include "core/messages/messagechangetuningcurve.h"
#include "core/messages/messagemodechanged.h"
#include "core/messages/messageprojectfile.h"
#include "core/messages/messagetuningcandidates.h"
#include <QStringList>

#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QFormLayout>
#include <QMessageBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QScrollArea>
#include <QSlider>
#include <QFontMetrics>

#include <cmath>
#include <algorithm>

#include "core/calculation/calculationmanager.h"
#include "core/calculation/algorithmfactorydescription.h"
#include "core/messages/messagecaluclationprogress.h"
#include "core/piano/pianomanager.h"
#include "core/system/log.h"

#include "dialogs/algorithmdialog/algorithmdialog.h"
#include "implementations/settingsforqt.h"
#include "displaysize.h"

namespace {
QString candidateLabel(const std::string& id)
{
    if (id == "custom") return QObject::tr("Courbe personnalisée 1");
    if (isCustomTuningCandidate(id))
        return QObject::tr("Courbe personnalisée %1").arg(QString::fromStdString(id.substr(7)));
    return QString::fromStdString(id);
}

void archiveCandidates(Piano& piano, const std::vector<TuningCandidateSummary>& candidates,
                       const std::string& selected)
{
    std::vector<TuningCandidateSummary> archive;
    // Une liste de candidats seuls reste entièrement visible après réouverture.
    // Pour les grandes comparaisons, conserver les cinq résultats habituels.
    const size_t baseCount = static_cast<size_t>(std::count_if(candidates.begin(), candidates.end(),
        [](const auto& c) { return !isCustomTuningCandidate(c.id); }));
    const size_t baseLimit = baseCount <= 12 ? baseCount : 5;
    if (isCustomTuningCandidate(selected))
    {
        for (const auto& candidate : piano.getTuningCandidates())
            if (!isCustomTuningCandidate(candidate.id)) archive.push_back(candidate);
    }
    for (const auto& candidate : candidates)
    {
        if (archive.size() >= baseLimit) break;
        if (isCustomTuningCandidate(candidate.id)) continue;
        if (candidate.similarToAnother) continue;
        if (candidate.pitches.size() != static_cast<size_t>(piano.getKeyboard().getNumberOfKeys())) continue;
        if (std::any_of(archive.begin(), archive.end(), [&](const auto& c) { return c.id == candidate.id; })) continue;
        archive.push_back(candidate);
        if (archive.size() == baseLimit) break;
    }
    const auto chosen = std::find_if(candidates.begin(), candidates.end(),
        [&](const auto& candidate) { return candidate.id == selected; });
    if (!isCustomTuningCandidate(selected) && chosen != candidates.end()
        && chosen->pitches.size() == static_cast<size_t>(piano.getKeyboard().getNumberOfKeys())
        && std::none_of(archive.begin(), archive.end(), [&](const auto& c) { return c.id == selected; }))
    {
        if (archive.size() == baseLimit && !archive.empty()) archive.pop_back();
        auto entry = *chosen;
        entry.similarToAnother = false;
        entry.similarToId.clear();
        archive.push_back(std::move(entry));
    }
    for (const auto& candidate : candidates)
    {
        if (!isCustomTuningCandidate(candidate.id)) continue;
        // Garder aussi le candidat dont provient chaque retouche.
        const auto source = std::find_if(candidates.begin(), candidates.end(),
            [&](const auto& c) { return c.id == candidate.sourceCandidateId; });
        if (source != candidates.end()
            && std::none_of(archive.begin(), archive.end(), [&](const auto& c) { return c.id == source->id; }))
            archive.push_back(*source);
    }
    for (const auto& candidate : candidates)
        if (isCustomTuningCandidate(candidate.id)
            && candidate.pitches.size() == static_cast<size_t>(piano.getKeyboard().getNumberOfKeys()))
            archive.push_back(candidate);
    piano.setTuningCandidates(archive, selected);
}
}


//-----------------------------------------------------------------------------
//                              Constructor
//-----------------------------------------------------------------------------

///////////////////////////////////////////////////////////////////////////////
/// \brief CalculationProgressGroup::CalculationProgressGroup
///
/// The constructor creates the graphics elements shown in the Calculation
/// progress group window. It uses a small progress bar and a small push
/// button which are included here as local classes overriding the
/// Qt standard classes.
/// \param core : Pointer to the core, needed to initialize the adapter
/// \param parent : Pointer to the parent widget
///////////////////////////////////////////////////////////////////////////////

CalculationProgressGroup::CalculationProgressGroup(Core *core, QWidget *parent)
    : DisplaySizeDependingGroupBox(parent, new QVBoxLayout, toFlag(MODE_CALCULATION)),
      MessageListener(),
      CalculationAdapter(core),
      mCalculationInProgress(false)
{
    QVBoxLayout *mainLayout = qobject_cast<QVBoxLayout*>(mMainWidgetContainer->layout());

    // V2 (2.4): affichage des entropies (H_moteur et H_commun).
    QHBoxLayout* entropyLayout = new QHBoxLayout;
    mainLayout->addLayout(entropyLayout);

    entropyLayout->addWidget(new QLabel(tr("H_moteur:")));
    entropyLayout->addWidget(mEntropyMoteurLabel = new QLabel(tr("—")));
    mEntropyMoteurLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    entropyLayout->addWidget(new QLabel(tr("H_commun:")));
    entropyLayout->addWidget(mEntropyCommunLabel = new QLabel(tr("—")));
    mEntropyCommunLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    QHBoxLayout* breakLayout = new QHBoxLayout;
    mainLayout->addLayout(breakLayout);
    breakLayout->addWidget(mBreakPenaltyLabel = new QLabel(tr("R_break = —")));
    breakLayout->addWidget(mObjectiveLabel = new QLabel(tr("J = —")));
    breakLayout->addStretch();

    QHBoxLayout *statusTextLayout = new QHBoxLayout;
    mainLayout->addLayout(statusTextLayout);

    statusTextLayout->addWidget(new QLabel(tr("Status:")));
    statusTextLayout->addWidget(mStatusLabel = new QLabel);
    mStatusLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    statusTextLayout->addStretch();

    QHBoxLayout* methodInfoLayout = new QHBoxLayout;
    mainLayout->addLayout(methodInfoLayout);
    methodInfoLayout->addWidget(mMethodParametersLabel = new QLabel);
    mMethodParametersLabel->setWordWrap(true);
    mMethodParametersLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    mCandidateControlsWidget = new QWidget(mMainWidgetContainer);
    QHBoxLayout* candidateLayout = new QHBoxLayout(mCandidateControlsWidget);
    candidateLayout->setContentsMargins(0, 0, 0, 0);
    mPreviousCandidateButton = new QPushButton(tr("‹"), mCandidateControlsWidget);
    mPreviousCandidateButton->setToolTip(tr("Courbe candidate précédente"));
    candidateLayout->addWidget(mPreviousCandidateButton);
    mCandidateSummaryLabel = new QLabel(mCandidateControlsWidget);
    mCandidateSummaryLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    mCandidateSummaryLabel->setToolTip(tr("Les notes vertes montrent la courbe sélectionnée. Cliquez sur « Choisir cette courbe » pour l'appliquer."));
    candidateLayout->addWidget(mCandidateSummaryLabel, 1);
    mNextCandidateButton = new QPushButton(tr("›"), mCandidateControlsWidget);
    mNextCandidateButton->setToolTip(tr("Courbe candidate suivante"));
    candidateLayout->addWidget(mNextCandidateButton);
    mApplyCandidateButton = new QPushButton(tr("Choisir cette courbe"), mCandidateControlsWidget);
    candidateLayout->addWidget(mApplyCandidateButton);
    mShowSimilarCandidates = new QCheckBox(tr("Afficher les similaires"), mCandidateControlsWidget);
    mShowSimilarCandidates->setToolTip(tr("Inclure les courbes écartées par le filtre de similarité."));
    candidateLayout->addWidget(mShowSimilarCandidates);
    mainLayout->addWidget(mCandidateControlsWidget);
    mCandidateControlsWidget->hide();
    QObject::connect(mPreviousCandidateButton, SIGNAL(clicked()), this, SLOT(showPreviousCandidate()));
    QObject::connect(mNextCandidateButton, SIGNAL(clicked()), this, SLOT(showNextCandidate()));
    QObject::connect(mApplyCandidateButton, SIGNAL(clicked()), this, SLOT(applyCurrentCandidate()));
    QObject::connect(mShowSimilarCandidates, SIGNAL(toggled(bool)), this, SLOT(toggleSimilarCandidates()));

    QHBoxLayout *progressLayout = new QHBoxLayout;
    mainLayout->addLayout(progressLayout);

    // Local class for a small push button
    class MinSizePushButton : public QPushButton
    {
    public:
        MinSizePushButton(QString text = QString()) :
            QPushButton(text)
        {
            setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Preferred);
        }

    private:
        virtual QSize minimumSizeHint() const override
        {
            QFontMetrics f(fontMetrics());
            // add also some extra spacing of 2 chars (x)
            return f.size(Qt::TextSingleLine, text() + "xx");
        }
        virtual QSize sizeHint() const override
        {
            QSize sh(QPushButton::sizeHint());
            sh.setWidth(std::max(minimumSizeHint().width(), sh.width()));
            return sh;
        }
    };

    // Local class for a small progress bar
    class MinSizeProgressBar : public QProgressBar
    {
    private:
        virtual QSize sizeHint() const override {return QSize(0, 0);}
    };

    // Add the progress bar
    progressLayout->addWidget(mCalculationProgressBar = new MinSizeProgressBar);
    mCalculationProgressBar->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    progressLayout->addWidget(mStartCancelButton = new MinSizePushButton);

    // Add the push button
    QPushButton *showAlgorithmInfo = new MinSizePushButton(tr("Info"));
    progressLayout->addWidget(showAlgorithmInfo);
    QObject::connect(showAlgorithmInfo, SIGNAL(clicked()), this, SLOT(showAlgorithmInfo()));

    // V2 (2.4): bouton « Évaluer l'entropie » (calcul hors optimisation).
    QPushButton* evaluateButton = new MinSizePushButton(tr("Évaluer"));
    progressLayout->addWidget(evaluateButton);
    QObject::connect(evaluateButton, SIGNAL(clicked()), this, SLOT(evaluateEntropy()));
    mEvaluateButton = evaluateButton;

    mainLayout->addStretch();

    // Reset the calculation
    onResetCalculation();

    // show algorithm information in the title
    updateTitle();

    // connect the start/cancel button with the cancel slot
    QObject::connect(mStartCancelButton, SIGNAL(clicked()), this, SLOT(startCancelPressed()));
}


//-----------------------------------------------------------------------------
//                  Message listener and dispatcher
//-----------------------------------------------------------------------------

///////////////////////////////////////////////////////////////////////////////
/// \brief Message handling.
///
/// This function controls the incoming messages about the calculation status
/// of the algorithm and takes action accordingly.
/// \param m : The incoming message
///////////////////////////////////////////////////////////////////////////////

void CalculationProgressGroup::handleMessage(MessagePtr m)
{
    if (m->getType() == Message::MSG_CALCULATION_PROGRESS)
    {
        auto mcp(std::static_pointer_cast<MessageCaluclationProgress>(m));
        switch (mcp->getCalculationType())
        {
        case MessageCaluclationProgress::CALCULATION_STARTED:
            clearCandidates();
            mCalculationInProgress = true;
            mEvaluateButton->setEnabled(false);
            mEntropyMoteurLabel->setText(tr("—"));
            mEntropyCommunLabel->setText(tr("—"));
            mBreakPenaltyLabel->setText(tr("R_break = —"));
            mObjectiveLabel->setText(tr("J = —"));
            mMethodParametersLabel->clear();
            // we started this calculation
            mStatusLabel->setText(tr("Calculation started"));
            mStartCancelButton->setText(tr("Stop calculation"));
            break;
        case MessageCaluclationProgress::CALCULATION_ENDED:
            if (!mCalculationInProgress) {return;}
            onResetCalculation();
            mCalculationInProgress = false;
            if (!mCandidates.empty()) updateCandidateDisplay(false);
            QMessageBox::information(this, tr("Calculation finished"), tr("The calculation finished successfully! Compare the candidate curves below, choose one, or switch to tuning."));
            break;
        case MessageCaluclationProgress::CALCULATION_PROGRESSED:
            if (!mCalculationInProgress) {return;}
            mCalculationProgressBar->setValue(mcp->getValue() * 100);
            break;
        case MessageCaluclationProgress::CALCULATION_ENTROPY_REDUCTION_STARTED:
            if (!mCalculationInProgress) {return;}
            mStatusLabel->setText(tr("Minimizing the entropy"));
            break;
        case MessageCaluclationProgress::CALCULATION_METHOD_UPDATED:
            if (!mCalculationInProgress) {return;}
            mMethodParametersLabel->setText(mcp->getStatusText());
            break;
        case MessageCaluclationProgress::CALCULATION_STATUS_UPDATED:
            if (!mCalculationInProgress) {return;}
            mStatusLabel->setText(mcp->getStatusText());
            break;
        case MessageCaluclationProgress::CALCULATION_FAILED:
            {
                QString errorText;
                switch (mcp->getErrorCode())
                {
                case MessageCaluclationProgress::CALCULATION_ERROR_NONE:
                    LogW("Calculation error message was sent but no error code was set");
                    errorText = tr("An unknown error occured during the calculation.");
                    break;
                case MessageCaluclationProgress::CALCULATION_ERROR_NO_DATA:
                    errorText = tr("No data available.");
                    break;
                case MessageCaluclationProgress::CALCULATION_ERROR_NOT_ALL_KEYS_RECORDED:
                    errorText = tr("Not all keys recorded");
                    break;
                case MessageCaluclationProgress::CALCULATION_ERROR_KEY_DATA_INCONSISTENT:
                    errorText = tr("Key data inconsistent.");
                    break;
                case MessageCaluclationProgress::CALCULATION_ERROR_NO_DATA_LEFTSECTION:
                    errorText = tr("Not enough keys recorded in left section.");
                    break;
                case MessageCaluclationProgress::CALCULATION_ERROR_NO_DATA_RIGHTSECTION:
                    errorText = tr("Not enough keys recorded in right section.");
                    break;
                default:
                    errorText = tr("Undefined error message.");
                    LogI("Undefined error message");
                    break;
                }

                QMessageBox::critical(this, tr("Calculation error"),
                                      QString("%1<br><br><b>%2: %3</b>").arg(errorText, tr("Error code"),
                                                               QString("%1").arg(mcp->getErrorCode())));

                onCancelCalculation();
                break;
            }
        default:
            break;
        }
    } else if (m->getType() == Message::MSG_PROJECT_FILE) {
        const auto file = std::static_pointer_cast<MessageProjectFile>(m);
        if (file->getFileMessageType() == MessageProjectFile::FILE_SAVED
            || file->getFileMessageType() == MessageProjectFile::FILE_EDITED) return;
        clearCandidates();
        if (file->getFileMessageType() == MessageProjectFile::FILE_OPENED)
        {
            const auto& piano = file->getPiano();
            mCandidates = piano.getTuningCandidates();
            for (size_t i = 0; i < mCandidates.size(); ++i)
                if (mCandidates[i].id == piano.getSelectedTuningCandidate())
                    mCandidateIndex = mAppliedCandidateIndex = static_cast<int>(i);
            if (!mCandidates.empty())
            {
                if (mCandidateIndex < 0) mCandidateIndex = mAppliedCandidateIndex = 0;
                updateCandidateDisplay(false);
            }
        }
        mEntropyMoteurLabel->setText(tr("—"));
        mEntropyCommunLabel->setText(tr("—"));
        mBreakPenaltyLabel->setText(tr("R_break = —"));
        mObjectiveLabel->setText(tr("J = —"));
        updateTitle();
    }
    else if (m->getType() == Message::MSG_CLEAR_RECORDING
        || m->getType() == Message::MSG_FINAL_KEY)
    {
        clearCandidates();
        if (!mCalculationInProgress)
            PianoManager::getSingletonPtr()->getPiano().clearTuningCandidates();
    }
    else if (m->getType() == Message::MSG_CHANGE_TUNING_CURVE)
    {
        auto change = std::static_pointer_cast<MessageChangeTuningCurve>(m);
        if (!mCalculationInProgress
            && change->getOrigin() == MessageChangeTuningCurve::Origin::Manual)
        {
            Piano& piano = PianoManager::getSingletonPtr()->getPiano();
            const int key = change->getKeyNumber();
            const double frequency = change->getFrequency();
            if (mAppliedCandidateIndex >= 0 && mAppliedCandidateIndex < static_cast<int>(mCandidates.size())
                && key >= 0 && key < piano.getKeyboard().getNumberOfKeys() && frequency > 0.0)
            {
                // Une courbe parcourue avec les flèches est un aperçu. Une retouche
                // doit partir de cet aperçu, même sans clic sur « Choisir ».
                const bool editingPreview = mCandidateIndex >= 0
                    && mCandidateIndex < static_cast<int>(mCandidates.size())
                    && mCandidateIndex != mAppliedCandidateIndex;
                const int sourceIndex = editingPreview ? mCandidateIndex : mAppliedCandidateIndex;
                if (editingPreview || !isCustomTuningCandidate(mCandidates[static_cast<size_t>(sourceIndex)].id))
                {
                    // L'original reste sélectionnable et sauvegardable.
                    archiveCandidates(piano, mCandidates, mCandidates[static_cast<size_t>(mAppliedCandidateIndex)].id);
                    TuningCandidateSummary custom = mCandidates[static_cast<size_t>(sourceIndex)];
                    if (custom.pitches.size() != static_cast<size_t>(piano.getKeyboard().getNumberOfKeys())) return;
                    custom.sourceCandidateId = custom.id;
                    custom.id = "custom";
                    for (int number = 2; std::any_of(mCandidates.begin(), mCandidates.end(),
                        [&](const auto& c) { return c.id == custom.id; }); ++number)
                        custom.id = "custom_" + std::to_string(number);
                    custom.similarToAnother = false;
                    custom.similarToId.clear();
                    mCandidates.push_back(std::move(custom));
                    mAppliedCandidateIndex = static_cast<int>(mCandidates.size()) - 1;
                    if (editingPreview)
                    {
                        const auto& pitches = mCandidates.back().pitches;
                        for (int k = 0; k < piano.getKeyboard().getNumberOfKeys(); ++k)
                        {
                            if (k == key) continue;
                            MessageHandler::send<MessageChangeTuningCurve>(k,
                                piano.getDefiningTempFrequency(k, pitches[static_cast<size_t>(k)], 440.0),
                                MessageChangeTuningCurve::Origin::Algorithm);
                        }
                        MessageHandler::send<MessageEvaluateEntropy>();
                    }
                }
                auto& custom = mCandidates[static_cast<size_t>(mAppliedCandidateIndex)];
                if (custom.pitches.size() == static_cast<size_t>(piano.getKeyboard().getNumberOfKeys()))
                {
                    const double et = piano.getDefiningTempFrequency(key, 0.0, 440.0);
                    if (et > 0.0) custom.pitches[static_cast<size_t>(key)] = 1200.0 * std::log2(frequency / et);
                    custom.objectiveAvailable = false;
                    mCustomEvaluationPending = true;
                    mCandidateIndex = mAppliedCandidateIndex;
                    archiveCandidates(piano, mCandidates, custom.id);
                    updateCandidateDisplay(false);
                }
            }
        }
    }
    else if (m->getType() == Message::MSG_ENTROPY_UPDATE)
    {
        auto meu(std::static_pointer_cast<MessageEntropyUpdate>(m));
        if (meu->isPreparing()) {
            mEntropyMoteurLabel->setText(tr("Préparation de l’évaluation…"));
            mEntropyCommunLabel->setText(tr("Préparation de l’évaluation…"));
            mBreakPenaltyLabel->setText(tr("R_break = —"));
            mObjectiveLabel->setText(tr("J = —"));
            return;
        }
        if (meu->hasFailed()) {
            mEntropyMoteurLabel->setText(tr("Évaluation indisponible"));
            mEntropyCommunLabel->setText(tr("Évaluation indisponible"));
            mBreakPenaltyLabel->setText(tr("R_break = —"));
            mObjectiveLabel->setText(tr("J = —"));
            mEvaluateButton->setEnabled(!mCalculationInProgress);
            return;
        }
        mEvaluateButton->setEnabled(!mCalculationInProgress);
        if (meu->hasBreakValue() && mAppliedCandidateIndex >= 0
            && mAppliedCandidateIndex < static_cast<int>(mCandidates.size())
            && isCustomTuningCandidate(mCandidates[static_cast<size_t>(mAppliedCandidateIndex)].id))
        {
            auto& custom = mCandidates[static_cast<size_t>(mAppliedCandidateIndex)];
            custom.hMoteur = meu->getHCourbeMoteur();
            custom.hCommun = meu->getHCourbeCommun();
            custom.commonEntropyAvailable = meu->hasCommonValues();
            custom.rBreak = meu->getRBreak();
            custom.objectiveAvailable = meu->hasObjective();
            if (custom.objectiveAvailable)
            {
                custom.objective = meu->getObjective();
                custom.selectionLambda = meu->getSelectionLambda();
            }
            mCustomEvaluationPending = false;
            archiveCandidates(PianoManager::getSingletonPtr()->getPiano(), mCandidates, custom.id);
            updateCandidateDisplay(false);
        }
        mEntropyMoteurLabel->setText(
            QString("H_rec = %1   H_courbe = %2   ΔH = %3")
            .arg(meu->getHRecMoteur(), 0, 'f', 6)
            .arg(meu->getHCourbeMoteur(), 0, 'f', 6)
            .arg(meu->getDeltaHMoteur(), 0, 'f', 6));
        if (meu->hasCommonValues())
        {
            mEntropyCommunLabel->setText(
                QString("H_rec = %1   H_courbe = %2   ΔH = %3")
                .arg(meu->getHRecCommun(), 0, 'f', 6)
                .arg(meu->getHCourbeCommun(), 0, 'f', 6)
                .arg(meu->getDeltaHCommun(), 0, 'f', 6));
        }
        else
        {
            mEntropyCommunLabel->setText(tr("Calculé à la fin"));
        }
        mBreakPenaltyLabel->setText(meu->hasBreakValue()
            ? tr("R_break = %1 cents²").arg(meu->getRBreak(), 0, 'f', 3)
            : tr("R_break = —"));
        mObjectiveLabel->setText(meu->hasObjective()
            ? tr("J = %1 (λ = %2)").arg(meu->getObjective(), 0, 'f', 6)
                .arg(meu->getSelectionLambda(), 0, 'g', 4)
            : tr("J = —"));
    }
    else if (m->getType() == Message::MSG_TUNING_CANDIDATES)
    {
        auto results = std::static_pointer_cast<MessageTuningCandidates>(m);
        mCandidates = results->getCandidates();
        archiveCandidates(PianoManager::getSingletonPtr()->getPiano(),
            mCandidates, results->getSelectedCandidateId());
        mCandidateIndex = -1;
        mAppliedCandidateIndex = -1;
        for (size_t i = 0; i < mCandidates.size(); ++i)
        {
            if (mCandidates[i].id == results->getSelectedCandidateId())
            {
                mCandidateIndex = static_cast<int>(i);
                mAppliedCandidateIndex = static_cast<int>(i);
                break;
            }
        }
        if (mCandidateIndex < 0 && !mCandidates.empty())
        {
            mCandidateIndex = 0;
            mAppliedCandidateIndex = 0;
        }
        if (!mCalculationInProgress && !mCandidates.empty())
            updateCandidateDisplay(false);
    }
    else if (m->getType() == Message::MSG_MODE_CHANGED)
    {
        auto mode = std::static_pointer_cast<MessageModeChanged>(m);
        if (mode->getMode() == MODE_CALCULATION && !mCandidates.empty())
            updateCandidateDisplay(mCandidateIndex != mAppliedCandidateIndex);
    }
}

std::vector<int> CalculationProgressGroup::visibleCandidateIndices() const
{
    std::vector<int> indices;
    for (size_t i = 0; i < mCandidates.size(); ++i)
        if (mShowSimilarCandidates->isChecked() || !mCandidates[i].similarToAnother)
            indices.push_back(static_cast<int>(i));
    return indices;
}

void CalculationProgressGroup::toggleSimilarCandidates()
{
    const auto visible = visibleCandidateIndices();
    if (visible.empty()) return;
    if (std::find(visible.begin(), visible.end(), mCandidateIndex) == visible.end())
        mCandidateIndex = visible.front();
    updateCandidateDisplay(mCandidateIndex != mAppliedCandidateIndex);
}

void CalculationProgressGroup::clearCandidates()
{
    mCustomEvaluationPending = false;
    mCandidates.clear();
    mCandidateIndex = -1;
    mAppliedCandidateIndex = -1;
    mCandidateControlsWidget->hide();
    MessageHandler::send<MessageTuningCandidatePreview>(std::vector<double>());
}

void CalculationProgressGroup::updateCandidateDisplay(bool previewCurve)
{
    if (mCandidateIndex < 0 || mCandidateIndex >= static_cast<int>(mCandidates.size()))
    {
        mCandidateControlsWidget->hide();
        return;
    }
    const auto& candidate = mCandidates[static_cast<size_t>(mCandidateIndex)];
    const auto visible = visibleCandidateIndices();
    const auto position = std::find(visible.begin(), visible.end(), mCandidateIndex);
    const int displayIndex = static_cast<int>(position - visible.begin());
    size_t similarCount = 0;
    for (const auto& item : mCandidates) if (item.similarToAnother) ++similarCount;
    mShowSimilarCandidates->setEnabled(similarCount > 0);
    mShowSimilarCandidates->setText(tr("Afficher les similaires (%1)").arg(static_cast<int>(similarCount)));
    QStringList scales;
    for (double scale : candidate.mollifierScales)
        scales.append(QStringLiteral("×%1").arg(scale, 0, 'g', 4));
    QString objectiveLabel = QStringLiteral("J");
    if (candidate.selectionLambda != candidate.optimizationLambda)
        objectiveLabel = tr("J (λ=%1)").arg(candidate.selectionLambda, 0, 'g', 4);
    mCandidateSummaryLabel->setText(
        tr("Aperçu %1/%2 : %3   λ = %4   Échelles = %5   H moteur = %6   R_break = %7 cents²   %8 = %9")
            .arg(displayIndex + 1)
            .arg(static_cast<int>(visible.size()))
            .arg(candidateLabel(candidate.id))
            .arg(candidate.optimizationLambda, 0, 'g', 4)
            .arg(scales.join(QStringLiteral(" → ")))
            .arg(candidate.hMoteur, 0, 'f', 6)
            .arg(candidate.rBreak, 0, 'f', 3)
            .arg(objectiveLabel)
            .arg(candidate.objectiveAvailable ? QString::number(candidate.objective, 'f', 6) : QStringLiteral("—")));
    const bool applied = mCandidateIndex == mAppliedCandidateIndex;
    if (isCustomTuningCandidate(candidate.id) && mCustomEvaluationPending)
        mCandidateSummaryLabel->setText(tr("Aperçu %1/%2 : %3 · Évaluation…")
            .arg(displayIndex + 1).arg(static_cast<int>(visible.size())).arg(candidateLabel(candidate.id)));
    mApplyCandidateButton->setText(applied ? tr("Courbe choisie") : tr("Choisir cette courbe"));
    mApplyCandidateButton->setEnabled(!applied);
    if (candidate.similarToAnother)
        mCandidateSummaryLabel->setToolTip(tr("Similaire à %1").arg(QString::fromStdString(candidate.similarToId)));
    else
        mCandidateSummaryLabel->setToolTip(tr("Les notes vertes montrent la courbe sélectionnée."));
    const bool multipleCandidates = visible.size() > 1;
    mPreviousCandidateButton->setEnabled(multipleCandidates);
    mNextCandidateButton->setEnabled(multipleCandidates);
    mCandidateControlsWidget->show();
    if (previewCurve)
        MessageHandler::send<MessageTuningCandidatePreview>(candidate.pitches);
    else
        MessageHandler::send<MessageTuningCandidatePreview>(std::vector<double>());
}

void CalculationProgressGroup::showPreviousCandidate()
{
    const auto visible = visibleCandidateIndices();
    if (visible.empty()) return;
    const auto pos = std::find(visible.begin(), visible.end(), mCandidateIndex);
    const int index = pos == visible.end() ? 0 : static_cast<int>(pos - visible.begin());
    mCandidateIndex = visible[(index + static_cast<int>(visible.size()) - 1) % visible.size()];
    updateCandidateDisplay(true);
}

void CalculationProgressGroup::showNextCandidate()
{
    const auto visible = visibleCandidateIndices();
    if (visible.empty()) return;
    const auto pos = std::find(visible.begin(), visible.end(), mCandidateIndex);
    const int index = pos == visible.end() ? -1 : static_cast<int>(pos - visible.begin());
    mCandidateIndex = visible[(index + 1) % visible.size()];
    updateCandidateDisplay(true);
}

void CalculationProgressGroup::applyCurrentCandidate()
{
    if (mCandidateIndex < 0 || mCandidateIndex >= static_cast<int>(mCandidates.size())) return;
    const auto& candidate = mCandidates[static_cast<size_t>(mCandidateIndex)];
    mCustomEvaluationPending = false;
    Piano& piano = PianoManager::getSingletonPtr()->getPiano();
    if (candidate.pitches.size() != static_cast<size_t>(piano.getKeyboard().getNumberOfKeys())) return;
    for (int key = 0; key < piano.getKeyboard().getNumberOfKeys(); ++key)
    {
        const double frequency = piano.getDefiningTempFrequency(
            key, candidate.pitches[static_cast<size_t>(key)], 440.0);
        if (std::abs(frequency - piano.getKey(key).getComputedFrequency()) > 1e-9)
            MessageHandler::send<MessageChangeTuningCurve>(
                key, frequency, MessageChangeTuningCurve::Origin::Algorithm);
    }
    mAppliedCandidateIndex = mCandidateIndex;
    archiveCandidates(piano, mCandidates, candidate.id);
    updateCandidateDisplay(false);
    mStatusLabel->setText(tr("Courbe %1 appliquée").arg(candidateLabel(candidate.id)));
    MessageHandler::send<MessageEvaluateEntropy>();
}


//-----------------------------------------------------------------------------
//                         Update algorithm title
//-----------------------------------------------------------------------------

///////////////////////////////////////////////////////////////////////////////
/// \brief Function to update the title of the algorithm in use
///////////////////////////////////////////////////////////////////////////////

void CalculationProgressGroup::updateTitle()
{
    if (mGroupBox)
    {
        auto algorithm = CalculationManager::getSingleton().getCurrentAlgorithmInformation();
        mGroupBox->setTitle(tr("Calculation with: %1").arg(QString::fromStdWString(algorithm->getName())));
    }
}


//-----------------------------------------------------------------------------
//                            Start calculation
//-----------------------------------------------------------------------------

///////////////////////////////////////////////////////////////////////////////
/// \brief Function called to start the calculation.
///
/// The function will also change the displayed text of the start button.
///////////////////////////////////////////////////////////////////////////////

void CalculationProgressGroup::onStartCalculation()
{
    CalculationAdapter::startCalculation();
}


//-----------------------------------------------------------------------------
//                           Cancel calculation
//-----------------------------------------------------------------------------

///////////////////////////////////////////////////////////////////////////////
/// \brief Function called to cancel the calculation.
///
/// The function will also change the displayed text of the start button.
///////////////////////////////////////////////////////////////////////////////

void CalculationProgressGroup::onCancelCalculation()
{
    mStatusLabel->setText(tr("Calculation canceled"));
    mCalculationProgressBar->setValue(0);
    mMethodParametersLabel->clear();
    mStartCancelButton->setText(tr("Start calculation"));
    mEvaluateButton->setEnabled(true);

    cancelCalculation();
    mCalculationInProgress = false;
}


//-----------------------------------------------------------------------------
//                          Reset calculation
//-----------------------------------------------------------------------------

///////////////////////////////////////////////////////////////////////////////
/// \brief Function called to reset the calculation.
///
/// The function will also change the displayed text of the start button.
///////////////////////////////////////////////////////////////////////////////

void CalculationProgressGroup::onResetCalculation()
{
    if (DisplaySizeDefines::getSingleton()->isLEq(DS_XSMALL))
    {
        mStatusLabel->setText(QString());  // not enough space for the text
    }
    else
    {
        mStatusLabel->setText(tr("Press the button to start the calculation"));
    }

    mCalculationProgressBar->setValue(0);
    mMethodParametersLabel->clear();
    mStartCancelButton->setText(tr("Start calculation"));
    mEvaluateButton->setEnabled(true);

    mCalculationInProgress = false;
}


//-----------------------------------------------------------------------------
//                      Start/Cancel button pressed
//-----------------------------------------------------------------------------

///////////////////////////////////////////////////////////////////////////////
/// \brief Slot called when the start and stop button was pressed
///////////////////////////////////////////////////////////////////////////////

void CalculationProgressGroup::startCancelPressed()
{
    if (mCalculationInProgress) onCancelCalculation();
    else onStartCalculation();
}


//-----------------------------------------------------------------------------
//                           Show algorithm info
//-----------------------------------------------------------------------------

///////////////////////////////////////////////////////////////////////////////
/// \brief Show information about the algorithm
///////////////////////////////////////////////////////////////////////////////

void CalculationProgressGroup::showAlgorithmInfo()
{
    AlgorithmDialog dialog(CalculationManager::getSingleton().getCurrentAlgorithmInformation(), PianoManager::getSingletonPtr()->getPiano(), parentWidget(), mCalculationInProgress);
    dialog.exec();
    CalculationManager::getSingleton().setCurrentAlgorithmInformation(dialog.getAlgorithmInformation());
    updateTitle();
}

void CalculationProgressGroup::evaluateEntropy()
{
    // V2 (2.4): demande l'évaluation à EntropyEvaluatorManager.
    // Le résultat arrivera via MSG_ENTROPY_UPDATE.
    mEvaluateButton->setEnabled(false);
    MessageHandler::send<MessageEvaluateEntropy>();
}
