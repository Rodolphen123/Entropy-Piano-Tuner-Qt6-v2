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
//     Gestionnaire temps réel des évaluations d'entropie (Lot 2.4)
//     Créé le : 28/11/2026
//=============================================================================


#ifndef ENTROPYEVALUATORMANAGER_H
#define ENTROPYEVALUATORMANAGER_H

#include "prerequisites.h"

#include "core/messages/messagelistener.h"
#include "core/piano/piano.h"
#include "entropyevaluator.h"

#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>

namespace entropyminimizerv2
{

    ///////////////////////////////////////////////////////////////////////////////
    /// \brief Singleton qui conserve les spectres préparés après le calcul.
    ///
    /// - S'instancie après le chargement du plugin, hors constructeur statique.
    /// - Écoute MSG_PROJECT_FILE pour mémoriser le Piano courant.
    /// - Écoute MSG_EVALUATE_ENTROPY : prépare l'évaluateur si besoin, calcule
    ///   H_rec et H_courbe, envoie MSG_ENTROPY_UPDATE.
    /// - Écoute les retouches manuelles de MSG_CHANGE_TUNING_CURVE. Les mises à
    ///   jour automatiques du moteur sont ignorées pour ne pas recalculer H à
    ///   chaque itération.
    ///////////////////////////////////////////////////////////////////////////////

    class EntropyEvaluatorManager : public MessageListener
    {
    public:
        static EntropyEvaluatorManager& getInstance();

        void handleMessage(MessagePtr m) override;

        // Paramètres de prétraitement (mis à jour depuis le XML si besoin).
        void setParameters(const EntropyEvaluator::Parameters& p);
        void setObjectiveReference(double lambda, double anchorWeight, int anchorEnd,
                                   const std::vector<double>& initialPitch);
        void setPreparedSpectra(std::vector<Key::SpectrumType> moteur,
                                std::vector<Key::SpectrumType> commun,
                                std::vector<Key::SpectrumType> moteurCalculate,
                                std::vector<Key::SpectrumType> communCalculate);

    private:
        EntropyEvaluatorManager();
        ~EntropyEvaluatorManager();
        EntropyEvaluatorManager(const EntropyEvaluatorManager&) = delete;
        EntropyEvaluatorManager& operator=(const EntropyEvaluatorManager&) = delete;

        void evaluate();
        void initializeAccumulators();
        void addShiftedSpectrum(Key::SpectrumType& accumulator,
                                const Key::SpectrumType& spectrum,
                                double shift, double factor, bool moteur) const;

        const Piano* mPiano = nullptr;
        EntropyEvaluator::Parameters mParams;
        std::vector<Key::SpectrumType> mMoteurSpectra;
        std::vector<Key::SpectrumType> mCommunSpectra;
        std::vector<Key::SpectrumType> mMoteurSpectraCalculate;
        std::vector<Key::SpectrumType> mCommunSpectraCalculate;
        std::vector<std::uint64_t> mPreparedInputSignatures;
        std::vector<double> mLastCurveShifts;
        Key::SpectrumType mAccumulatorMoteur;
        Key::SpectrumType mAccumulatorCommun;
        double mHRecMoteur = 0.0;
        double mHRecCommun = 0.0;
        std::vector<double> mObjectiveInitialPitch;
        double mSelectionLambda = 0.0;
        double mAnchorWeight = 0.0;
        int mAnchorEnd = 0;
        bool mAccumulatorsReady = false;
        bool mPrepared = false;
        bool mPreparing = false;
        std::uint64_t mPreparationGeneration = 0;
        std::thread mPreparationThread;
        std::mutex mMutex;
    };

} // namespace entropyminimizerv2

#endif // ENTROPYEVALUATORMANAGER_H
