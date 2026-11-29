#ifndef MESSAGEEVALUATEENTROPY_H
#define MESSAGEEVALUATEENTROPY_H

#include "prerequisites.h"
#include "messages/message.h"

///////////////////////////////////////////////////////////////////////////////
/// \brief Message de demande d'évaluation d'entropie (V2 2.4).
///
/// Envoyé par CalculationProgressGroup (app/) au clic sur « Évaluer »
/// ou après une retouche manuelle. Reçu par EntropyEvaluatorManager
/// (module entropyminimizerv2), qui prépare les spectres si besoin, calcule
/// H_rec et H_courbe, et renvoie MessageEntropyUpdate.
///////////////////////////////////////////////////////////////////////////////

class EPT_EXTERN MessageEvaluateEntropy : public Message
{
public:
    MessageEvaluateEntropy() : Message(Message::MSG_EVALUATE_ENTROPY) {}
};

typedef std::shared_ptr<MessageEvaluateEntropy> MessageEvaluateEntropyPtr;

#endif // MESSAGEEVALUATEENTROPY_H