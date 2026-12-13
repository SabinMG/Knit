#include "knit/retained/widgets/Label.hpp"

#include "knit/retained/Binding.hpp"

namespace knit::retained {

bool Label::canBind(const PropertyBase&) const { return true; }

void Label::showBoundValue(const PropertyBase& property) { setText(property.toString()); }

} // namespace knit::retained
