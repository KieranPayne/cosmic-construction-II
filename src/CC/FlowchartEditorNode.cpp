#include "FlowchartEditorInternal.hpp"

#include <SFML/Graphics/VertexArray.hpp>
#include <cstdint>
#include <string>
#include <vector>

namespace cc
{
    using namespace flowchart_editor_detail;

    namespace
    {
        bool MatchesDescriptors(const std::vector<ParamSlot> &slots,
                                const std::vector<ParamDescriptor> &descriptors)
        {
            if (slots.size() != descriptors.size())
                return false;

            for (std::size_t i = 0; i < slots.size(); ++i)
            {
                if (slots[i].label != descriptors[i].label || slots[i].valueType != descriptors[i].type)
                    return false;
            }
            return true;
        }

        std::vector<sf::Vertex> MakeRectPoly(sf::FloatRect rect, sf::Color color)
        {
            const sf::Vector2f p = rect.position;
            const sf::Vector2f s = rect.size;
            return {
                sf::Vertex{{p.x, p.y}, color, {}},
                sf::Vertex{{p.x + s.x, p.y}, color, {}},
                sf::Vertex{{p.x + s.x, p.y + s.y}, color, {}},
                sf::Vertex{{p.x, p.y + s.y}, color, {}},
            };
        }

        sf::VertexArray FormArr(const std::vector<std::vector<sf::Vertex>> &polys)
        {
            std::size_t totalVerts = 0;
            for (const auto &poly : polys)
                totalVerts += 3 * poly.size();

            sf::VertexArray arr(sf::PrimitiveType::Triangles, totalVerts);
            std::size_t out = 0;
            for (const auto &poly : polys)
            {
                if (poly.empty())
                    continue;

                sf::Vector2f posSum(0.f, 0.f);
                int rSum = 0, gSum = 0, bSum = 0;
                for (const auto &v : poly)
                {
                    posSum += v.position;
                    rSum += v.color.r;
                    gSum += v.color.g;
                    bSum += v.color.b;
                }

                const float count = static_cast<float>(poly.size());
                const sf::Vector2f avgPos = posSum / count;
                const sf::Color avgColor(static_cast<uint8_t>(rSum / poly.size()),
                                         static_cast<uint8_t>(gSum / poly.size()),
                                         static_cast<uint8_t>(bSum / poly.size()));

                for (std::size_t k = 0; k < poly.size(); ++k)
                {
                    const sf::Vertex &curr = poly[k];
                    const sf::Vertex &next = poly[(k + 1) % poly.size()];
                    arr[out++] = sf::Vertex{avgPos, avgColor, {}};
                    arr[out++] = curr;
                    arr[out++] = next;
                }
            }
            return arr;
        }
    }

    // -------------------------------------------------------------------------
    // EditorNode
    // -------------------------------------------------------------------------

    sf::Vector2f FlowchartEditor::EditorNode::GetInputPinPosition() const
    {
        return {bounds.position.x + bounds.size.x * 0.5f, bounds.position.y};
    }

    sf::Vector2f FlowchartEditor::EditorNode::GetOutputPinPosition(int port) const
    {
        // Spread evenly about the middle of the bottom edge.
        const float offset = (port - (GetOutputCount() - 1) * 0.5f) * outputSpacing;
        return {bounds.position.x + bounds.size.x * 0.5f + offset, bounds.position.y + bounds.size.y};
    }

    bool FlowchartEditor::EditorNode::IsInputPinHit(sf::Vector2f worldPos, float radius) const
    {
        return hasInput && DistanceSquared(worldPos, GetInputPinPosition()) <= radius * radius;
    }

    int FlowchartEditor::EditorNode::FindOutputPinAt(sf::Vector2f worldPos, float radius) const
    {
        for (int port = 0; port < GetOutputCount(); ++port)
        {
            if (DistanceSquared(worldPos, GetOutputPinPosition(port)) <= radius * radius)
                return port;
        }
        return -1;
    }

    FlowchartEditor::ParamSlot *FlowchartEditor::EditorNode::FindSlotAt(sf::Vector2f worldPos,
                                                                        std::optional<ValueType> requiredType)
    {
        return const_cast<ParamSlot *>(
            static_cast<const EditorNode *>(this)->FindSlotAt(worldPos, requiredType));
    }

    const FlowchartEditor::ParamSlot *FlowchartEditor::EditorNode::FindSlotAt(sf::Vector2f worldPos,
                                                                              std::optional<ValueType> requiredType) const
    {
        if (!bounds.contains(worldPos))
            return nullptr;

        for (const ParamSlot &slot : paramSlots)
        {
            if (const ParamSlot *hit = slot.FindSlotAt(worldPos, requiredType))
                return hit;
        }
        return nullptr;
    }

    void FlowchartEditor::EditorNode::RebuildSlots()
    {
        paramSlots.clear();
        if (!node)
            return;

        const std::vector<ParamDescriptor> descriptors = node->GetParamDescriptors();
        paramSlots.reserve(descriptors.size());
        for (const ParamDescriptor &descriptor : descriptors)
            paramSlots.push_back(ParamSlot::FromDescriptor(descriptor));
    }

    bool FlowchartEditor::EditorNode::SyncWithNode()
    {
        bool anyDirty = false;
        for (ParamSlot &slot : paramSlots)
        {
            if (slot.ConsumeDirty())
                anyDirty = true;
        }
        if (!anyDirty || !node)
            return false;

        const std::vector<ParamDescriptor> descriptors = node->GetParamDescriptors();
        if (!MatchesDescriptors(paramSlots, descriptors))
        {
            paramSlots.clear();
            paramSlots.reserve(descriptors.size());
            for (const ParamDescriptor &descriptor : descriptors)
                paramSlots.push_back(ParamSlot::FromDescriptor(descriptor));
        }
        else
        {
            for (std::size_t i = 0; i < paramSlots.size(); ++i)
                paramSlots[i].RebindTarget(descriptors[i].target);
        }

        return true;
    }

    void FlowchartEditor::EditorNode::UpdateLayout(const FlowchartEditor &editor, const ScreenTransform &transform)
    {
        if (!node)
            return;

        const auto *definition = editor.FindNodeDefinition(*node);
        const std::string titleStr = (definition && definition->getDisplayName)
                                         ? definition->getDisplayName(*node)
                                         : (node->name.empty() ? "Node" : node->name);

        const float titleWidth = MeasureTextWidth(titleStr, TITLE_FONT_SIZE);
        const float titleHeight = defaultFont.getLineSpacing(TITLE_FONT_SIZE);

        const std::size_t slotCount = paramSlots.size();
        std::vector<sf::Vector2f> slotSizes(slotCount);
        std::vector<float> labelWidths(slotCount, 0.f);

        float maxContentWidth = std::max(SLOT_SIZE.x, titleWidth);

        hasInput = definition ? definition->hasInput : true;
        outputLabels = definition ? definition->outputs : std::vector<std::string>{std::string{}};

        float widestLabel = 0.f;
        bool anyLabel = false;
        for (const std::string &label : outputLabels)
        {
            if (label.empty())
                continue;
            widestLabel = std::max(widestLabel, MeasureTextWidth(label, PARAM_FONT_SIZE));
            anyLabel = true;
        }
        outputLabelHeight = anyLabel ? defaultFont.getLineSpacing(PARAM_FONT_SIZE) : 0.f;
        maxContentWidth = std::max(maxContentWidth, widestLabel);

        // A multiple of two grid steps keeps every pin on the grid, so wires leave it straight.
        const float neededSpacing = std::max(PIN_SIZE * 2.f, widestLabel + SUB_SLOT_GAP);
        outputSpacing = GetOutputCount() > 1
                            ? std::ceil(neededSpacing / (GRID_SIZE * 2.f)) * GRID_SIZE * 2.f
                            : 0.f;
        maxContentWidth = std::max(maxContentWidth, GetOutputCount() * outputSpacing - NODE_MARGIN * 2.f);
        float slotsHeight = 0.f;

        for (std::size_t i = 0; i < slotCount; ++i)
        {
            slotSizes[i] = paramSlots[i].MeasureWorldSize(transform);
            labelWidths[i] = paramSlots[i].GetLabelWorldWidth();

            const float rowWidth = (labelWidths[i] > 0.f ? labelWidths[i] + LABEL_GAP : 0.f) + slotSizes[i].x;
            maxContentWidth = std::max(maxContentWidth, rowWidth);
            slotsHeight += slotSizes[i].y + (i > 0 ? SLOT_GAP : 0.f);
        }

        const float innerHeight = titleHeight + (slotCount > 0 ? TITLE_GAP + slotsHeight : 0.f);
        const float verticalMargin = slotCount > 0 ? NODE_MARGIN : COMPACT_MARGIN;
        const sf::Vector2f nodeSize{maxContentWidth + NODE_MARGIN * 2.f, innerHeight + verticalMargin * 2.f + outputLabelHeight};
        const sf::Vector2f topLeft = node->position - nodeSize * 0.5f;
        bounds = sf::FloatRect(topLeft, nodeSize);

        float cursorY = topLeft.y + NODE_MARGIN + titleHeight + TITLE_GAP;
        for (std::size_t i = 0; i < slotCount; ++i)
        {
            if (labelWidths[i] > 0.f)
            {
                const sf::Vector2f labelWorld{topLeft.x + NODE_MARGIN, cursorY + slotSizes[i].y * 0.5f};
                paramSlots[i].SetLabelScreenPosition(
                    sf::Vector2f(editor.renderTarget->mapCoordsToPixel(labelWorld)));
            }

            const float labelOffset = labelWidths[i] > 0.f ? labelWidths[i] + LABEL_GAP : 0.f;
            paramSlots[i].ArrangeLayout({topLeft.x + NODE_MARGIN + labelOffset, cursorY},
                                        *editor.renderTarget, transform);
            cursorY += slotSizes[i].y + SLOT_GAP;
        }
    }

    void FlowchartEditor::EditorNode::DrawRunningOutline(sf::RenderTarget &target) const
    {
        // Green copies of the body and pins, each grown outwards. Drawing the node on top leaves the outline.
        auto grown = [](sf::FloatRect rect)
        {
            const sf::Vector2f edge{RUNNING_OUTLINE_THICKNESS, RUNNING_OUTLINE_THICKNESS};
            return MakeRectPoly({rect.position - edge, rect.size + edge * 2.f}, ACTIVE_COLOR);
        };
        auto pinRect = [](sf::Vector2f center)
        {
            const sf::Vector2f size{PIN_SIZE, PIN_SIZE};
            return sf::FloatRect(center - size * 0.5f, size);
        };

        std::vector<std::vector<sf::Vertex>> polys{grown(bounds)};
        if (hasInput)
            polys.push_back(grown(pinRect(GetInputPinPosition())));
        for (int port = 0; port < GetOutputCount(); ++port)
            polys.push_back(grown(pinRect(GetOutputPinPosition(port))));
        target.draw(FormArr(polys));
    }

    void FlowchartEditor::EditorNode::Render(const FlowchartEditor &editor,
                                             const ScreenTransform &transform,
                                             bool highlightInputPin,
                                             int highlightOutputPort,
                                             bool hovered) const
    {
        if (!node)
            return;

        const auto *definition = editor.FindNodeDefinition(*node);
        const std::string titleStr = (definition && definition->getDisplayName)
                                         ? definition->getDisplayName(*node)
                                         : (node->name.empty() ? "Node" : node->name);

        const float titleHeight = defaultFont.getLineSpacing(TITLE_FONT_SIZE);
        const sf::Vector2f topLeft = bounds.position;
        const sf::Vector2f nodeSize = bounds.size;

        // Draw node background and title divider in world space.
        sf::Color nodeColor = editor.GetNodeColor(*node);
        if (hovered)
        {
            auto lighten = [](std::uint8_t channel)
            { return static_cast<std::uint8_t>(channel + (255 - channel) * HOVER_NODE_LIGHTEN); };
            nodeColor = {lighten(nodeColor.r), lighten(nodeColor.g), lighten(nodeColor.b), nodeColor.a};
        }
        const sf::Color outlineColor(
            static_cast<uint8_t>(nodeColor.r * NODE_OUTLINE_SHADE),
            static_cast<uint8_t>(nodeColor.g * NODE_OUTLINE_SHADE),
            static_cast<uint8_t>(nodeColor.b * NODE_OUTLINE_SHADE),
            nodeColor.a);

        // Shrinks a rectangle by the same amount on every side.
        auto inset = [](sf::FloatRect rect, float amount)
        {
            return sf::FloatRect(rect.position + sf::Vector2f{amount, amount},
                                 rect.size - sf::Vector2f{amount, amount} * 2.f);
        };

        const float dividerWidth = nodeSize.x * 0.8f;
        const float dividerHeight = 1.5f;
        const float dividerX = topLeft.x + (nodeSize.x - dividerWidth) * 0.5f;
        const float dividerY = topLeft.y + NODE_MARGIN + titleHeight + (TITLE_GAP - dividerHeight) * 0.3f;

        std::vector<std::vector<sf::Vertex>> polys{
            MakeRectPoly(bounds, outlineColor),
            MakeRectPoly(inset(bounds, NODE_OUTLINE_THICKNESS), nodeColor)};
        if (!paramSlots.empty())
            polys.push_back(MakeRectPoly({{dividerX, dividerY}, {dividerWidth, dividerHeight}}, outlineColor));
        editor.renderTarget->draw(FormArr(polys));

        // Draw incoming (top) and outgoing (bottom) connection pins in world space.
        // From the inside out: an outline-coloured centre, a node-coloured ring, then the node's outline
        // on the half outside the body only. outward is -1 for the top pin and 1 for the bottom pin.
        auto drawPin = [&](sf::Vector2f pinCenter, float outward, bool highlighted)
        {
            const sf::FloatRect outer(pinCenter - sf::Vector2f{PIN_SIZE, PIN_SIZE} * 0.5f,
                                      {PIN_SIZE, PIN_SIZE});
            const sf::FloatRect ring = inset(outer, NODE_OUTLINE_THICKNESS);
            const sf::FloatRect center = inset(ring, PIN_RING_THICKNESS);

            // Reaches just far enough into the node to join up with the body outline.
            const float outlineHeight = PIN_SIZE * 0.5f + NODE_OUTLINE_THICKNESS;
            const sf::FloatRect outline({outer.position.x,
                                         outward < 0.f ? outer.position.y
                                                       : pinCenter.y - NODE_OUTLINE_THICKNESS},
                                        {PIN_SIZE, outlineHeight});

            editor.renderTarget->draw(FormArr({
                MakeRectPoly(outline, outlineColor),
                MakeRectPoly(ring, nodeColor),
                MakeRectPoly(center, highlighted ? PIN_HIGHLIGHT_COLOR : outlineColor),
            }));
        };

        if (hasInput)
            drawPin(GetInputPinPosition(), -1.f, highlightInputPin);
        for (int port = 0; port < GetOutputCount(); ++port)
            drawPin(GetOutputPinPosition(port), 1.f, port == highlightOutputPort);

        // Without parameters, the title sits in the middle of the node.
        const float titleCenterY = paramSlots.empty() ? topLeft.y + (nodeSize.y - outputLabelHeight) * 0.5f
                                                      : topLeft.y + NODE_MARGIN + titleHeight * 0.5f;
        const sf::Vector2f titleScreenCenter(editor.renderTarget->mapCoordsToPixel({node->position.x, titleCenterY}));

        const unsigned int scaledTitleCharSize = ComputeScaledCharSize(TITLE_FONT_SIZE, transform.zoom);
        const unsigned int scaledParamCharSize = ComputeScaledCharSize(PARAM_FONT_SIZE, transform.zoom);

        ScreenSpaceScope screenScope(*editor.renderTarget);

        sf::Text titleText(defaultFont, titleStr, scaledTitleCharSize);
        titleText.setFillColor(NODE_TEXT_COLOR);
        const sf::FloatRect tb = titleText.getLocalBounds();
        titleText.setPosition({titleScreenCenter.x - (tb.position.x + tb.size.x * 0.5f),
                               titleScreenCenter.y - (tb.position.y + tb.size.y * 0.5f)});
        editor.renderTarget->draw(titleText);

        for (const ParamSlot &slot : paramSlots)
            slot.DrawBase(*editor.renderTarget, scaledParamCharSize);

        // Output labels sit just above their pins.
        const float labelCenterY = topLeft.y + nodeSize.y - outputLabelHeight * 0.5f -
                                   (paramSlots.empty() ? COMPACT_MARGIN : NODE_MARGIN);
        for (int port = 0; port < GetOutputCount(); ++port)
        {
            if (outputLabels[port].empty())
                continue;

            // The view is in screen pixels here, so map through the node's world view.
            const sf::Vector2f center(editor.renderTarget->mapCoordsToPixel(
                {GetOutputPinPosition(port).x, labelCenterY}, screenScope.PreviousView()));

            sf::Text label(defaultFont, outputLabels[port], scaledParamCharSize);
            label.setFillColor(NODE_TEXT_COLOR);
            const sf::FloatRect lb = label.getLocalBounds();
            label.setPosition({center.x - (lb.position.x + lb.size.x * 0.5f),
                               center.y - (lb.position.y + lb.size.y * 0.5f)});
            editor.renderTarget->draw(label);
        }
    }
}