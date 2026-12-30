#include "SlithyAction.h"

class ActionSacredStandard : public Sapphire::ScriptAPI::SlithyAction
{
public:
  ActionSacredStandard() : SlithyAction( 3220 ) {}
};

EXPOSE_SCRIPT( ActionSacredStandard );
