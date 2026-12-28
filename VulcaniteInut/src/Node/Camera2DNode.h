#pragma once

#include "Node/Node.h"

class Camera2DNode : public Node {
public:
	Camera2DNode();
	~Camera2DNode() override;

	Vulcanite::Entity AddNode(Vulcanite::Scene& scene) const override;
	bool DrawInspectors(Vulcanite::Scene& scene, Vulcanite::Entity entity) const override;
};
