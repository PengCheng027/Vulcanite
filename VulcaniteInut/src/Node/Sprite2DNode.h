#pragma once

#include "Node/Node.h"

class Sprite2DNode : public Node {
public:
	Sprite2DNode();
	~Sprite2DNode() override;

	Vulcanite::Entity AddNode(Vulcanite::Scene& scene) const override;
	void DrawInspectors(Vulcanite::Scene& scene, Vulcanite::Entity entity) const override;
};
