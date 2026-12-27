#include "quest/classquest/relic/RelicReborn.h"

using namespace Sapphire;

// A Relic Reborn (Artemis Bow)
class JobBrd001 : public ScriptAPI::RelicReborn
{
public:
  JobBrd001() : RelicReborn( 66661 ) {}
};

EXPOSE_SCRIPT( JobBrd001 );
