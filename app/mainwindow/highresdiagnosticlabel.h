#ifndef HIGHRESDIAGNOSTICLABEL_H
#define HIGHRESDIAGNOSTICLABEL_H

#include <QLabel>
#include "core/messages/messagelistener.h"

class Key;

class HighResDiagnosticLabel : public QLabel, public MessageListener
{
    Q_OBJECT
public:
    explicit HighResDiagnosticLabel(QWidget* parent = nullptr);
    ~HighResDiagnosticLabel() override = default;

private:
    void handleMessage(MessagePtr m) override;
    void updateFromKey(const Key* key);
    void resetDisplay();
};

#endif // HIGHRESDIAGNOSTICLABEL_H
