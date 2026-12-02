#include "FlowchartEditor.hpp"
#include "Utils.hpp"

namespace cc
{
    FlowchartEditor::FlowchartEditor(sf::RenderTarget *renderTarget)
    {
        this->renderTarget = renderTarget;
        fontLoaded = font.openFromFile("content/resources/fonts/default font.ttf");
    }

    void FlowchartEditor::OpenForHuman(Human *human)
    {
        if (!human)
            return;

        targetHumanId = human->id;
        connectionStartIndex = -1;
        moving = false;
        selectedNodeIndex = -1;
        selectedConnectionIndex = -1;
        placingNode = false;
        flowchartDirty = false;

        // Clone via Serializer so live lockstep state is never mutated directly
        Serializer writer(Serializer::Mode::WRITE, Serializer::Format::BINARY);
        human->flowchart.Serialize(writer);

        Serializer reader(Serializer::Mode::READ, Serializer::Format::BINARY, {}, writer.binary());
        workingFlowchart.Serialize(reader);
    }

    void FlowchartEditor::Update(double dt, InputState &inputState)
    {
        ImGui::SetNextWindowPos({0, 0});
        ImGui::SetNextWindowSize({200, 0});
        ImGui::Begin("Choose Mode");

        ImGui::Text("Edit Mode");
        const char *editModes[] = {"Add", "Remove", "Move", "Edit Data"};
        int currentMode = static_cast<int>(editMode);

        if (ImGui::Combo("##mode", &currentMode, editModes, IM_ARRAYSIZE(editModes)))
        {
            editMode = static_cast<EditMode>(currentMode);

            connectionStartIndex = -1;
            moving = false;
            selectedNodeIndex = -1;
            selectedConnectionIndex = -1;
            placingNode = false;
        }

        ImGui::Separator();
        if (ImGui::Button("Apply to Human") && targetHumanId != 0)
        {
            flowchartDirty = true;
        }

        ImGui::End();

        if (!placingNode)
        {
            camera.Update(dt, inputState, renderTarget);
        }

        int hoverIndex = HoveringNodeIndex(inputState);

        if (editMode == EditMode::ADD)
        {
            if (!placingNode && inputState.Pressed(sf::Mouse::Button::Left) &&
                !camera.GetPanning() && !ImGui::GetIO().WantCaptureMouse)
            {
                if (connectionStartIndex != -1)
                {
                    if (hoverIndex != -1 && hoverIndex != connectionStartIndex)
                    {
                        bool exists = false;
                        for (const auto &c : workingFlowchart.connections)
                        {
                            if (c->inputIndex == connectionStartIndex && c->outputIndex == hoverIndex)
                            {
                                exists = true;
                                break;
                            }
                        }
                        if (!exists)
                        {
                            auto *c = new FlowchartConnection();
                            c->inputIndex = connectionStartIndex;
                            c->outputIndex = hoverIndex;
                            workingFlowchart.AddConnection(c);
                        }
                    }
                    connectionStartIndex = -1;
                }
                else
                {
                    if (hoverIndex == -1)
                    {
                        auto defaultNode = std::make_unique<FlowchartAction>();
                        defaultNode->SetAction(ActionType::WAIT, ActionWaitParams{.ticks = 60});
                        defaultNode->position = camera.ToWorldPos(inputState.mousePosition, renderTarget);

                        pendingNode = std::move(defaultNode);
                        placingNode = true;
                        newNodeJustOpened = true;
                    }
                    else
                    {
                        connectionStartIndex = hoverIndex;
                    }
                }
            }

            if (placingNode)
            {
                DrawNewNodeEditor();
            }
        }
        else if (editMode == EditMode::REMOVE)
        {
            if (inputState.Pressed(sf::Mouse::Button::Left) &&
                !camera.GetPanning() && !ImGui::GetIO().WantCaptureMouse)
            {
                if (hoverIndex != -1)
                {
                    RemoveNodeAt(hoverIndex);
                    selectedConnectionIndex = -1;

                    if (selectedNodeIndex == hoverIndex)
                    {
                        selectedNodeIndex = -1;
                    }
                    else if (selectedNodeIndex > hoverIndex)
                    {
                        --selectedNodeIndex;
                    }

                    connectionStartIndex = -1;
                }
                else
                {
                    int connectionIndex = HoveringConnectionIndex(inputState);
                    if (connectionIndex != -1)
                    {
                        RemoveConnectionAt(connectionIndex);
                        selectedConnectionIndex = -1;
                    }
                }
            }
        }
        else if (editMode == EditMode::MOVE)
        {
            if (inputState.Pressed(sf::Mouse::Button::Left) &&
                !camera.GetPanning() && !ImGui::GetIO().WantCaptureMouse)
            {
                if (hoverIndex != -1)
                {
                    moving = true;
                    moveIndex = hoverIndex;
                    moveMouseStartPos = camera.ToWorldPos(inputState.mousePosition, renderTarget);
                    moveNodeStartPos = workingFlowchart.nodes[hoverIndex]->position;
                }
            }
            if (moving)
            {
                sf::Vector2f newPos = camera.ToWorldPos(inputState.mousePosition, renderTarget);
                if (moveIndex >= 0 && moveIndex < static_cast<int>(workingFlowchart.nodes.size()))
                {
                    workingFlowchart.nodes[moveIndex]->position = moveNodeStartPos + newPos - moveMouseStartPos;
                }
                if (inputState.Released(sf::Mouse::Button::Left))
                {
                    moving = false;
                }
            }
        }
        else if (editMode == EditMode::EDIT)
        {
            if (inputState.Pressed(sf::Mouse::Button::Left) &&
                !camera.GetPanning() && !ImGui::GetIO().WantCaptureMouse)
            {
                if (hoverIndex != -1)
                {
                    if (selectedNodeIndex != hoverIndex)
                    {
                        selectionChanged = true;
                    }
                    selectedNodeIndex = hoverIndex;
                    selectedConnectionIndex = -1;
                }
                else
                {
                    int connectionIndex = HoveringConnectionIndex(inputState);
                    if (connectionIndex != -1)
                    {
                        if (selectedConnectionIndex != connectionIndex)
                        {
                            selectionChanged = true;
                        }
                        selectedConnectionIndex = connectionIndex;
                        selectedNodeIndex = -1;
                    }
                    else
                    {
                        selectedNodeIndex = -1;
                        selectedConnectionIndex = -1;
                    }
                }
            }
            DrawSelectionEditor();
        }
    }

    void FlowchartEditor::DrawNodeFields(FlowchartNode *node)
    {
        if (!node)
            return;

        char nameBuf[128];
        std::strncpy(nameBuf, node->name.c_str(), sizeof(nameBuf));
        nameBuf[sizeof(nameBuf) - 1] = '\0';
        if (ImGui::InputText("Name", nameBuf, sizeof(nameBuf)))
        {
            node->name = nameBuf;
        }

        if (node->type == FlowchartNodeType::ACTION)
        {
            auto *actionNode = static_cast<FlowchartAction *>(node);

            const char *actionNames[] = {"None", "Destroy Tile", "Pathfind", "Pick Up Item", "Wait"};
            int currentType = static_cast<int>(actionNode->actionType);
            if (ImGui::Combo("Action Type", &currentType, actionNames, IM_ARRAYSIZE(actionNames)))
            {
                auto newType = static_cast<ActionType>(currentType);
                switch (newType)
                {
                case ActionType::DESTROY_TILE:
                    actionNode->SetAction(newType, ActionDestroyTileParams{});
                    break;
                case ActionType::PATHFIND:
                    actionNode->SetAction(newType, ActionPathfindParams{});
                    break;
                case ActionType::PICK_UP_ITEM:
                    actionNode->SetAction(newType, ActionPickUpItemParams{});
                    break;
                case ActionType::WAIT:
                    actionNode->SetAction(newType, ActionWaitParams{});
                    break;
                default:
                    actionNode->SetAction(ActionType::NONE);
                    break;
                }
            }

            ImGui::Separator();

            switch (actionNode->actionType)
            {
            case ActionType::DESTROY_TILE:
            {
                auto &p = std::get<ActionDestroyTileParams>(actionNode->actionParams);
                const char *dirs[] = {"Up (0)", "Right (1)", "Down (2)", "Left (3)"};
                ImGui::Combo("Direction", &p.direction, dirs, IM_ARRAYSIZE(dirs));
                break;
            }
            case ActionType::PATHFIND:
            {
                auto &p = std::get<ActionPathfindParams>(actionNode->actionParams);
                ImGui::Checkbox("Goal Is Position", &p.goalIsPosition);
                if (p.goalIsPosition)
                {
                    int pos[2] = {p.goalPos.x, p.goalPos.y};
                    if (ImGui::InputInt2("Goal Tile", pos))
                    {
                        p.goalPos = {pos[0], pos[1]};
                    }
                }
                else
                {
                    int tileType = static_cast<int>(p.goalType);
                    if (ImGui::InputInt("Target Tile ID", &tileType))
                    {
                        p.goalType = static_cast<uint16_t>(std::max(0, tileType));
                    }
                }
                break;
            }
            case ActionType::PICK_UP_ITEM:
            {
                auto &p = std::get<ActionPickUpItemParams>(actionNode->actionParams);
                int itemType = static_cast<int>(p.type);
                if (ImGui::InputInt("Item Type ID", &itemType))
                {
                    p.type = static_cast<ItemData::ItemType>(std::max(0, itemType));
                }

                ImGui::Checkbox("Pick Up In Front", &p.pickUpInFront);
                if (p.pickUpInFront)
                {
                    int dir = static_cast<int>(p.direction);
                    const char *dirs[] = {"Up (0)", "Right (1)", "Down (2)", "Left (3)"};
                    if (ImGui::Combo("Direction", &dir, dirs, IM_ARRAYSIZE(dirs)))
                    {
                        p.direction = static_cast<uint8_t>(dir);
                    }
                }
                break;
            }
            case ActionType::WAIT:
            {
                auto &p = std::get<ActionWaitParams>(actionNode->actionParams);
                ImGui::InputInt("Ticks", &p.ticks);
                if (p.ticks < 0)
                {
                    p.ticks = 0;
                }
                break;
            }
            default:
                break;
            }
        }
    }

    void FlowchartEditor::DrawSelectionEditor()
    {
        if (selectedNodeIndex >= static_cast<int>(workingFlowchart.nodes.size()))
        {
            selectedNodeIndex = -1;
        }
        if (selectedConnectionIndex >= static_cast<int>(workingFlowchart.connections.size()))
        {
            selectedConnectionIndex = -1;
        }
        if (selectedNodeIndex < 0 && selectedConnectionIndex < 0)
        {
            return;
        }

        bool open = true;
        ImGui::SetNextWindowPos({0, 120}, ImGuiCond_Once);
        ImGui::SetNextWindowSize({300, 250}, ImGuiCond_Once);
        ImGui::Begin("Node Editor", &open);

        selectionChanged = false;

        if (selectedNodeIndex >= 0)
        {
            DrawNodeFields(workingFlowchart.nodes[selectedNodeIndex].get());
        }
        else if (selectedConnectionIndex >= 0)
        {
            const auto &conn = workingFlowchart.connections[selectedConnectionIndex];
            ImGui::Text("Connection: %d -> %d", conn->inputIndex, conn->outputIndex);
        }

        ImGui::End();

        if (!open)
        {
            selectedNodeIndex = -1;
            selectedConnectionIndex = -1;
        }
    }

    void FlowchartEditor::DrawNewNodeEditor()
    {
        if (newNodeJustOpened)
        {
            ImGui::OpenPopup("New Node");
        }

        ImVec2 display = ImGui::GetIO().DisplaySize;
        ImGui::SetNextWindowPos(
            ImVec2(display.x * 0.5f, display.y * 0.5f),
            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(350, 300), ImGuiCond_Appearing);

        if (!ImGui::BeginPopupModal("New Node", nullptr, ImGuiWindowFlags_NoCollapse))
        {
            placingNode = false;
            pendingNode.reset();
            return;
        }

        float footerHeight = ImGui::GetStyle().ItemSpacing.y * 2.f + ImGui::GetFrameHeight() + 1.f;
        ImGui::BeginChild("fields", ImVec2(0, -footerHeight));

        const char *nodeKinds[] = {"Action", "Start"};
        int kindIndex = (pendingNode && pendingNode->type == FlowchartNodeType::START) ? 1 : 0;
        if (ImGui::Combo("Node Type", &kindIndex, nodeKinds, IM_ARRAYSIZE(nodeKinds)))
        {
            sf::Vector2f savedPos = pendingNode ? pendingNode->position : sf::Vector2f{0.f, 0.f};
            if (kindIndex == 1)
            {
                pendingNode = std::make_unique<FlowchartStartNode>();
            }
            else
            {
                auto actionNode = std::make_unique<FlowchartAction>();
                actionNode->SetAction(ActionType::WAIT, ActionWaitParams{.ticks = 60});
                pendingNode = std::move(actionNode);
            }
            pendingNode->position = savedPos;
        }

        ImGui::Separator();
        DrawNodeFields(pendingNode.get());

        ImGui::EndChild();
        newNodeJustOpened = false;

        ImGui::Separator();
        if (ImGui::Button("Done"))
        {
            if (pendingNode)
            {
                workingFlowchart.nodes.push_back(std::move(pendingNode));
            }
            placingNode = false;
            ImGui::CloseCurrentPopup();
        }

        ImGui::SameLine();
        if (ImGui::Button("Cancel"))
        {
            pendingNode.reset();
            placingNode = false;
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }

    std::string FlowchartEditor::GetNodeDisplayName(const FlowchartNode &node) const
    {
        if (!node.name.empty())
            return node.name;

        if (node.type == FlowchartNodeType::START)
            return "Start";

        if (node.type == FlowchartNodeType::ACTION)
        {
            const auto &actionNode = static_cast<const FlowchartAction &>(node);
            switch (actionNode.actionType)
            {
            case ActionType::DESTROY_TILE: return "Destroy Tile";
            case ActionType::PATHFIND:     return "Pathfind";
            case ActionType::PICK_UP_ITEM: return "Pick Up Item";
            case ActionType::WAIT:         return "Wait";
            default:                       return "Action";
            }
        }
        return "Node";
    }

    sf::Color FlowchartEditor::GetNodeColor(const FlowchartNode &node) const
    {
        if (node.type == FlowchartNodeType::START)
            return sf::Color(60, 170, 90);
        if (node.type == FlowchartNodeType::ACTION)
            return sf::Color(70, 130, 210);
        return sf::Color(140, 140, 140);
    }

    void FlowchartEditor::DrawNodeCircle(const FlowchartNode &node)
    {
        sf::CircleShape circle(NODE_RADIUS);
        circle.setOrigin({NODE_RADIUS, NODE_RADIUS});
        circle.setPosition(node.position);
        circle.setFillColor(GetNodeColor(node));
        renderTarget->draw(circle);
    }

    void FlowchartEditor::DrawNodeLabel(const FlowchartNode &node)
    {
        std::string label = GetNodeDisplayName(node);
        if (label.empty())
            return;

        const float worldTextSize = 16.f;
        float zoom = static_cast<float>(renderTarget->getSize().x) /
                     renderTarget->getView().getSize().x;
        int pixelSize = static_cast<int>(std::lround(worldTextSize * zoom / 4.f)) * 4;
        pixelSize = std::clamp(pixelSize, 8, 256);

        sf::Text text(font, label, pixelSize);
        text.setScale({worldTextSize / pixelSize, worldTextSize / pixelSize});
        text.setFillColor(sf::Color::White);

        sf::FloatRect bounds = text.getLocalBounds();
        text.setOrigin({bounds.position.x + bounds.size.x / 2.f,
                        bounds.position.y + bounds.size.y});

        const float padding = 3.f;
        float textWidth = bounds.size.x * text.getScale().x;
        float textHeight = bounds.size.y * text.getScale().y;

        sf::Vector2f textPos = {node.position.x,
                                node.position.y - NODE_RADIUS - 4.f - padding};
        text.setPosition(textPos);

        sf::RectangleShape box({textWidth + padding * 2.f, textHeight + padding * 2.f});
        box.setPosition({textPos.x - textWidth / 2.f - padding,
                         textPos.y - textHeight - padding});
        box.setFillColor(sf::Color(0, 0, 0, 150));

        renderTarget->draw(box);
        renderTarget->draw(text);
    }

    sf::Vector2f FlowchartEditor::ConnectionOffsetVector(
        const FlowchartNode &startNode, const FlowchartNode &endNode) const
    {
        sf::Vector2f delta = endNode.position - startNode.position;
        if (delta.lengthSquared() == 0.f)
            return {0.f, 0.f};

        sf::Vector2f dir = delta.normalized();
        return sf::Vector2f(-dir.y, dir.x) * (CONNECTION_THICKNESS * 1.5f);
    }

    bool FlowchartEditor::HasReverseConnection(int index) const
    {
        const auto &c = workingFlowchart.connections[index];
        for (int j = 0; j < static_cast<int>(workingFlowchart.connections.size()); ++j)
        {
            const auto &other = workingFlowchart.connections[j];
            if (j != index && other->inputIndex == c->outputIndex && other->outputIndex == c->inputIndex)
            {
                return true;
            }
        }
        return false;
    }

    void FlowchartEditor::DrawConnectionArrow(
        const FlowchartConnection &conn, bool offsetLine, bool highlight)
    {
        int nodeCount = static_cast<int>(workingFlowchart.nodes.size());
        if (conn.inputIndex < 0 || conn.inputIndex >= nodeCount ||
            conn.outputIndex < 0 || conn.outputIndex >= nodeCount)
            return;

        const FlowchartNode &startNode = *workingFlowchart.nodes[conn.inputIndex];
        const FlowchartNode &endNode = *workingFlowchart.nodes[conn.outputIndex];

        sf::Vector2f startPos = startNode.position;
        sf::Vector2f endPos = endNode.position;
        sf::Vector2f delta = endPos - startPos;
        if (delta.lengthSquared() == 0.f)
            return;

        sf::Vector2f dirVector = delta.normalized();
        if (offsetLine)
        {
            sf::Vector2f offset = ConnectionOffsetVector(startNode, endNode);
            startPos += offset;
            endPos += offset;
        }

        float headLength = CONNECTION_THICKNESS / 3.f * 10.f;
        float headWidth = CONNECTION_THICKNESS / 3.f * 10.f;

        startPos += dirVector * (NODE_RADIUS - CONNECTION_THICKNESS);
        endPos -= dirVector * NODE_RADIUS;

        DrawArrow(
            renderTarget, startPos, endPos,
            highlight ? sf::Color::Yellow : sf::Color::White,
            CONNECTION_THICKNESS, headLength, headWidth);
    }

    void FlowchartEditor::Render(InputState &inputState)
    {
        sf::View original = renderTarget->getView();

        renderTarget->setView(renderTarget->getDefaultView());
        sf::RectangleShape background(sf::Vector2f(renderTarget->getSize()));
        background.setFillColor(sf::Color(45, 45, 48));
        renderTarget->draw(background);

        camera.SetView(renderTarget);

        for (int i = 0; i < static_cast<int>(workingFlowchart.connections.size()); ++i)
        {
            DrawConnectionArrow(
                *workingFlowchart.connections[i],
                HasReverseConnection(i),
                i == selectedConnectionIndex);
        }

        for (const auto &n : workingFlowchart.nodes)
        {
            DrawNodeCircle(*n);
        }

        if (placingNode && pendingNode)
        {
            DrawNodeCircle(*pendingNode);
        }

        if (fontLoaded)
        {
            for (const auto &n : workingFlowchart.nodes)
            {
                DrawNodeLabel(*n);
            }
            if (placingNode && pendingNode)
            {
                DrawNodeLabel(*pendingNode);
            }
        }

        if (selectedNodeIndex >= 0 && selectedNodeIndex < static_cast<int>(workingFlowchart.nodes.size()))
        {
            sf::CircleShape outline(NODE_RADIUS);
            outline.setOrigin({NODE_RADIUS, NODE_RADIUS});
            outline.setPosition(workingFlowchart.nodes[selectedNodeIndex]->position);
            outline.setFillColor(sf::Color::Transparent);
            outline.setOutlineColor(sf::Color::White);
            outline.setOutlineThickness(3.f);
            renderTarget->draw(outline);
        }

        if (connectionStartIndex >= 0 && connectionStartIndex < static_cast<int>(workingFlowchart.nodes.size()))
        {
            const FlowchartNode &startNode = *workingFlowchart.nodes[connectionStartIndex];
            sf::Vector2f mouseWorld = camera.ToWorldPos(inputState.mousePosition, renderTarget);
            sf::Vector2f delta = mouseWorld - startNode.position;

            if (delta.lengthSquared() > 0.f)
            {
                sf::Vector2f startPos = startNode.position + delta.normalized() * (NODE_RADIUS - CONNECTION_THICKNESS);
                float headLength = CONNECTION_THICKNESS / 3.f * 10.f;
                float headWidth = CONNECTION_THICKNESS / 3.f * 10.f;

                DrawArrow(
                    renderTarget, startPos, mouseWorld,
                    sf::Color::White, CONNECTION_THICKNESS, headLength, headWidth);
            }

            DrawNodeCircle(startNode);
        }

        renderTarget->setView(original);
    }

    int FlowchartEditor::HoveringNodeIndex(InputState &inputState)
    {
        sf::Vector2f worldMousePos = camera.ToWorldPos(inputState.mousePosition, renderTarget);

        for (int i = static_cast<int>(workingFlowchart.nodes.size()) - 1; i >= 0; --i)
        {
            if ((workingFlowchart.nodes[i]->position - worldMousePos).length() <= NODE_RADIUS)
            {
                return i;
            }
        }
        return -1;
    }

    int FlowchartEditor::HoveringConnectionIndex(InputState &inputState)
    {
        sf::Vector2f mouseWorld = camera.ToWorldPos(inputState.mousePosition, renderTarget);
        int nodeCount = static_cast<int>(workingFlowchart.nodes.size());

        for (int i = static_cast<int>(workingFlowchart.connections.size()) - 1; i >= 0; --i)
        {
            const auto &conn = workingFlowchart.connections[i];
            if (conn->inputIndex < 0 || conn->inputIndex >= nodeCount ||
                conn->outputIndex < 0 || conn->outputIndex >= nodeCount)
                continue;

            const FlowchartNode &startNode = *workingFlowchart.nodes[conn->inputIndex];
            const FlowchartNode &endNode = *workingFlowchart.nodes[conn->outputIndex];

            sf::Vector2f offset = HasReverseConnection(i)
                                      ? ConnectionOffsetVector(startNode, endNode)
                                      : sf::Vector2f(0.f, 0.f);

            sf::Vector2f start = startNode.position + offset;
            sf::Vector2f end = endNode.position + offset;
            sf::Vector2f segment = end - start;
            sf::Vector2f toMouse = mouseWorld - start;

            float lengthSquared = segment.x * segment.x + segment.y * segment.y;
            if (lengthSquared == 0.f)
                continue;

            float t = std::clamp((toMouse.x * segment.x + toMouse.y * segment.y) / lengthSquared, 0.f, 1.f);
            sf::Vector2f closestPoint = start + segment * t;

            float dx = mouseWorld.x - closestPoint.x;
            float dy = mouseWorld.y - closestPoint.y;
            float halfThickness = CONNECTION_THICKNESS / 2.f;

            if (dx * dx + dy * dy <= halfThickness * halfThickness)
            {
                return i;
            }
        }
        return -1;
    }

    void FlowchartEditor::RemoveConnectionAt(int index)
    {
        if (index < 0 || index >= static_cast<int>(workingFlowchart.connections.size()))
            return;

        workingFlowchart.connections.erase(workingFlowchart.connections.begin() + index);
    }

    void FlowchartEditor::RemoveNodeAt(int index)
    {
        if (index < 0 || index >= static_cast<int>(workingFlowchart.nodes.size()))
            return;

        auto &conns = workingFlowchart.connections;
        conns.erase(
            std::remove_if(conns.begin(), conns.end(), [index](const std::unique_ptr<FlowchartConnection> &c) {
                return c->inputIndex == index || c->outputIndex == index;
            }),
            conns.end());

        for (auto &c : conns)
        {
            if (c->inputIndex > index)
                --c->inputIndex;
            if (c->outputIndex > index)
                --c->outputIndex;
        }

        workingFlowchart.nodes.erase(workingFlowchart.nodes.begin() + index);
    }

    bool FlowchartEditor::ConsumeFlowchartDirty()
    {
        bool wasDirty = flowchartDirty;
        flowchartDirty = false;
        return wasDirty;
    }

    FlowchartChange FlowchartEditor::BuildFlowchartChange() const
    {
        FlowchartChange change;
        change.humanId = targetHumanId;

        Serializer writer(Serializer::Mode::WRITE, Serializer::Format::BINARY);
        const_cast<Flowchart &>(workingFlowchart).Serialize(writer);

        Serializer reader(Serializer::Mode::READ, Serializer::Format::BINARY, {}, writer.binary());
        change.flowchart.Serialize(reader);

        return change;
    }
}