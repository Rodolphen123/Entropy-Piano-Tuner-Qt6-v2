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
#ifndef TAKECHECKERWIDGET_H
#define TAKECHECKERWIDGET_H

#include <QLabel>
#include <QPushButton>
#include <QWidget>
#include "core/adapters/modeselectoradapter.h"
#include "core/messages/messagelistener.h"
#include "core/piano/piano.h"

class KeyboardGraphicsView;

class TakeCheckerWidget : public QWidget, public MessageListener
{
    Q_OBJECT
public:
    explicit TakeCheckerWidget(QWidget* parent = nullptr);

    void setKeyboardView(KeyboardGraphicsView* view);
    void setPiano(const Piano* piano);

public slots:
    void onModeChanged(OperationMode mode);

protected:
    void handleMessage(MessagePtr m) override;

private slots:
    void onButtonToggled(bool checked);

private:
    void refreshCheck();
    void applyDefaultCheckState();

    QPushButton* mCheckButton = nullptr;
    QLabel* mSummaryLabel = nullptr;
    KeyboardGraphicsView* mKeyboardView = nullptr;
    const Piano* mPiano = nullptr;
    OperationMode mCurrentMode = MODE_IDLE;
};

#endif // TAKECHECKERWIDGET_H
