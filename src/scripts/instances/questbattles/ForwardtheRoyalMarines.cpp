#include "InteractiveQuestBattle.h"

using namespace Sapphire;

class ForwardtheRoyalMarines : public ScriptAPI::InteractiveQuestBattle
{
public:
  ForwardtheRoyalMarines() :
    InteractiveQuestBattle( 135, "ForwardtheRoyalMarines", { 485.581f, 16.4954f, 74.0622f }, 3, 4,
      {
        { 2005843, 5887312, 21, { 428.733f, 7.8889f, 129.076f } },
        { 2005844, 5887315, 21, { 467.399f, 3.891f, 79.6098f } },
        { 2005845, 5887318, 21, { 465.551f, 3.909f, 109.756f } },
        { 2005846, 5887321, 21, { 410.471f, 3.909f, 73.0244f } }
      } )
  {
  }
};

EXPOSE_SCRIPT( ForwardtheRoyalMarines );
