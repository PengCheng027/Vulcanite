#pragma once

#include "Node/Node.h"

class EmptyNode : public Node {
public:
	EmptyNode();
	~EmptyNode() override;

	Vulcanite::Entity AddNode(Vulcanite::Scene& scene) const override;
	bool DrawInspectors(Vulcanite::Scene& scene, Vulcanite::Entity entity) const override;
};
