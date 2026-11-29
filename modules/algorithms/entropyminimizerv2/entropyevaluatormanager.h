#ifndef ENTROPYEVALUATORMANAGER_H
#define ENTROPYEVALUATORMANAGER_H

#include "prerequisites.h"

#include "core/messages/messagelistener.h"
#include "core/piano/piano.h"
#include "entropyevaluator.h"

#include <cstdint>
#include <mutex>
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
        void setPreparedSpectra(std::vector<Key::SpectrumType> moteur,
                                std::vector<Key::SpectrumType> commun);

    private:
        EntropyEvaluatorManager();
        ~EntropyEvaluatorManager() = default;
        EntropyEvaluatorManager(const EntropyEvaluatorManager&) = delete;
        EntropyEvaluatorManager& operator=(const EntropyEvaluatorManager&) = delete;

        void evaluate();

        const Piano* mPiano = nullptr;
        EntropyEvaluator::Parameters mParams;
        std::vector<Key::SpectrumType> mMoteurSpectra;
        std::vector<Key::SpectrumType> mCommunSpectra;
        std::vector<std::uint64_t> mPreparedInputSignatures;
        bool mPrepared = false;
        std::mutex mMutex;
    };

} // namespace entropyminimizerv2

#endif // ENTROPYEVALUATORMANAGER_H
