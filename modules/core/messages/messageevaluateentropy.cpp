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
 //                          Message : evaluate entropy (V2 2.4)
 //=============================================================================
 // Copyright 2026 Rodolphe Nesti
 // Based on Entropy Piano Tuner (Copyright 2016 Haye Hinrichsen, Christoph Wick)
 // Created: 2026-11-28


///////////////////////////////////////////////////////////////////////////////
/// \brief Message de demande d'évaluation d'entropie (V2 2.4).
///
/// Envoyé par CalculationProgressGroup (app/) au clic sur « Évaluer »
/// ou après une retouche manuelle. Reçu par EntropyEvaluatorManager
/// (module entropyminimizerv2), qui prépare les spectres si besoin, calcule
/// H_rec et H_courbe, et renvoie MessageEntropyUpdate.
///////////////////////////////////////////////////////////////////////////////

#include "messageevaluateentropy.h"