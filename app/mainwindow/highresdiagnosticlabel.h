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
 //                    Diagnostic HighResB de la touche courante
 //                    (Sous-CDC 1.9 ter)
 //                    Created: 2026-12-06
 //=============================================================================
 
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
