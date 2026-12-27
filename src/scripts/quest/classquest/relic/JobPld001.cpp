#include "quest/classquest/relic/RelicReborn.h"

using namespace Sapphire;

// A Relic Reborn (Curtana)
class JobPld001 : public ScriptAPI::RelicReborn
{
public:
  JobPld001() : RelicReborn( 66656 ) {}
};

EXPOSE_SCRIPT( JobPld001 );
