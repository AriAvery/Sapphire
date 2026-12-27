#include "quest/classquest/relic/RelicReborn.h"

using namespace Sapphire;

// A Relic Reborn (The Veil of Wiyu)
class JobSmn001 : public ScriptAPI::RelicReborn
{
public:
  JobSmn001() : RelicReborn( 66662 ) {}
};

EXPOSE_SCRIPT( JobSmn001 );
