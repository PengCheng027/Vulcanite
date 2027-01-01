#pragma once

#include "Node/Node.h"

class AnimationPlayerNode : public Node {
public:
	AnimationPlayerNode();
	~AnimationPlayerNode() override;

	Vulcanite::Entity AddNode(Vulcanite::Scene& scene) const override;
	bool DrawInspectors(Vulcanite::Scene& scene, Vulcanite::Entity entity) const override;
};
