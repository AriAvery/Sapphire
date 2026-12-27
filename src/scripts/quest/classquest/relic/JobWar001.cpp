#include "quest/classquest/relic/RelicReborn.h"

using namespace Sapphire;

// A Relic Reborn (Bravura)
class JobWar001 : public ScriptAPI::RelicReborn
{
public:
  JobWar001() : RelicReborn( 66655 ) {}
};

EXPOSE_SCRIPT( JobWar001 );
