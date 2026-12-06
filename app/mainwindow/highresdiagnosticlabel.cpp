#include "highresdiagnosticlabel.h"
#include <algorithm>
#include <QFontMetrics>
#include "../core/messages/messagefinalkey.h"
#include "../core/messages/messagekeyselectionchanged.h"
#include "../core/piano/key.h"

HighResDiagnosticLabel::HighResDiagnosticLabel(QWidget* parent)
    : QLabel(parent)
{
    setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    setWhatsThis(tr("Displays high-resolution spectral inharmonicity diagnostics (1.9) for the selected key. Read-only."));

    // Largeur fixe basée sur le pire cas (Sous-CDC 1.9 ter §2.1)
    const QFontMetrics fm(fontMetrics());
    const int w1 = fm.horizontalAdvance("peaks: 99   K: 99");
    const int w2 = fm.horizontalAdvance("n: 10\u219225    C: 0.00");
    const int w3 = fm.horizontalAdvance("B: 9.9e-4");
    setFixedWidth(std::max({ w1, w2, w3 }) + 6);

    resetDisplay();
}

void HighResDiagnosticLabel::resetDisplay()
{
    setText(QStringLiteral("HighResB : \u2014"));
}

void HighResDiagnosticLabel::updateFromKey(const Key* key)
{
    if (!key)
    {
        resetDisplay();
        return;
    }

    const auto& peaksData = key->getHighResPeaks();
    if (peaksData.candidates.empty())
    {
        resetDisplay();
        return;
    }

    const int peaksCount = static_cast<int>(peaksData.candidates.size());
    const auto& est = key->getHighResInharmonicityEstimate();

    const QString line1 = QString("peaks: %1   K: %2")
        .arg(peaksCount)
        .arg(est.validPartials);

    if (!est.identifiable || est.validPartials == 0)
    {
        const QString line2 = QString("n: \u2014       C: %1")
            .arg(est.confidence, 0, 'f', 2);
        const QString line3 = QString("B: \u2014");
        setText(line1 + "\n" + line2 + "\n" + line3);
    }
    else
    {
        const QString line2 = QString("n: %1\u2192%2    C: %3")
            .arg(est.minPartial)
            .arg(est.maxPartial)
            .arg(est.confidence, 0, 'f', 2);
        const QString line3 = QString("B: %1")
            .arg(est.B, 0, 'e', 1);
        setText(line1 + "\n" + line2 + "\n" + line3);
    }
}


void HighResDiagnosticLabel::handleMessage(MessagePtr m)
{
    switch (m->getType())
    {
    case Message::MSG_RECORDING_STARTED:
    case Message::MSG_PROJECT_FILE:
        resetDisplay();
        break;

    case Message::MSG_FINAL_KEY:
    {
        auto message = std::static_pointer_cast<MessageFinalKey>(m);
        updateFromKey(message->getFinalKey().get());
        break;
    }

    case Message::MSG_KEY_SELECTION_CHANGED:
    {
        auto message = std::static_pointer_cast<MessageKeySelectionChanged>(m);
        updateFromKey(message->getKey());
        break;
    }

    default:
        break;
    }
}
