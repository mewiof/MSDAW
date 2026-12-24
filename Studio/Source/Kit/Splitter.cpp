#include "Kit/Splitter.h"

#include <memory>

namespace daw {
	Splitter::Splitter(Kit& kit, ElementHandle parent, bool horizontal, std::function<void()> onStart, std::function<void(f32)> onMove) {
		mElement = kit.Box(parent, horizontal ? "splitter-row" : "splitter-column");
		const std::shared_ptr<Vec2> from = std::make_shared<Vec2>();
		ui::ElementEvents& events = kit.GetContext().Events(mElement);
		events.onMouseDown = [&kit, from, onStart = std::move(onStart)] {
			*from = kit.GetContext().GetPointerPosition();
			onStart();
		};
		events.onPressDrag = [&kit, from, horizontal, onMove = std::move(onMove)](Vec2 at) { onMove((horizontal ? at.y - from->y : at.x - from->x) / kit.GetScale()); };
	}
}
