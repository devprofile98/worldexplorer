
#include "editor.h"

#include <optional>
#include <random>
#include <variant>

#include "GLFW/glfw3.h"
#include "application.h"
#include "camera.h"
#include "glm/ext/vector_float3.hpp"
#include "glm/geometric.hpp"
#include "glm/gtx/string_cast.hpp"
#include "imgui.h"
#include "input_manager.h"
#include "instance.h"
#include "model.h"
#include "model_registery.h"
#include "physics.h"
#include "point_light.h"
#include "shapes.h"
#include "utils.h"

static glm::vec3 starting_scale;
static glm::vec3 starting_pos;
static glm::vec2 starting_coord;
static bool starting_touch = false;

static LineGroup boneDebugLines;
static LineGroup boneDebugLinesGreen;

std::pair<LineGroup*, LineGroup*> getbonelinegroup() { return {&boneDebugLines, &boneDebugLinesGreen}; }

static bool isPopopOpen = false;

void EditorIO::onMouseClick(MouseEvent event) {
    auto click = std::get<Click>(event);

    // std::cout << "Click is double clic or not ? " << click.isMouseDoubleClicked << std::endl;
    // if (click.isMouseDoubleClicked) {
    // Core::Logger::warn("{}", "not a double click");
    if (click.click == GLFW_MOUSE_BUTTON_MIDDLE) {
        isPopopOpen = true;
    }
    // }
}

static bool isAddShapeOpen = false;
void AddShapeMenu() {
    if (isAddShapeOpen) {
        ImGui::OpenPopup("AddShapeMenu");
        isAddShapeOpen = false;
    }

    if (ImGui::BeginPopup("AddShapeMenu")) {
        ImGui::Text("Shapes");
        ImGui::Separator();
        if (ImGui::MenuItem("Plane")) {
            ModelRegistry::instance().registerModel("my_plane", [](Application* app) -> LoadModelResult {
                PlaneLoader model = PlaneLoader{app};
                model.onLoad(app, nullptr);
                return {model.getModel(), Visibility_User};
            });
        }
        if (ImGui::MenuItem("Cube")) {
            ModelRegistry::instance().registerModel("cube my", [](Application* app) -> LoadModelResult {
                CubeLoader model = CubeLoader{app};
                model.onLoad(app, nullptr);
                return {model.getModel(), Visibility_User};
            });
        }
        if (ImGui::MenuItem("Sphere")) {
        }
        if (ImGui::MenuItem("Stairs")) {
        }
        if (ImGui::MenuItem("Cylinder")) {
            ModelRegistry::instance().registerModel("my_cylinder", [](Application* app) -> LoadModelResult {
                CylinderLoader model = CylinderLoader{app};
                model.onLoad(app, nullptr);
                return {model.getModel(), Visibility_User};
            });
        }

        ImGui::EndPopup();
    }
}

void Editor::renderEditor() {
    if (isPopopOpen) {
        ImGui::OpenPopup("FloatContext");
        isPopopOpen = false;
    }

    if (ImGui::BeginPopup("FloatContext")) {
        ImGui::Text("Options");
        ImGui::Separator();
        if (ImGui::MenuItem("Shapes ->")) { /* ... */
            isPopopOpen = false;
            ImGui::CloseCurrentPopup();
            isAddShapeOpen = true;
        }
        if (ImGui::MenuItem("Rename")) { /* ... */
        }
        ImGui::EndPopup();
    }

    AddShapeMenu();
}

void EditorIO::onMouseMove(MouseEvent event) {}

void GizmoElement::setGizmoVisibility(bool visibility) {
    BaseModel* gizmos[] = {GizmoElement::z, GizmoElement::x, GizmoElement::y};
    for (auto& gizmo : gizmos) {
        if (gizmo != nullptr) {
            gizmo->setVisible(visibility);
        }
    }
}

void GizmoElement::setGizmoModel(GizmoMode mode) {
    GizmoElement::mMode = mode;
    BaseModel* gizmos[] = {GizmoElement::z, GizmoElement::x, GizmoElement::y};
    if (mMode == GizmoModeTranslation || mMode == GizmoModeRotation) {
        for (auto& gizmo : gizmos) {
            for (auto& [id, mesh] : gizmo->mFlattenMeshes) {
                if (mesh.mName == "Cube.001") {
                    mesh.setVisible(false);
                }
            }
        }
    } else {
        for (auto& gizmo : gizmos) {
            for (auto& [id, mesh] : gizmo->mFlattenMeshes) {
                if (mesh.mName == "Cube.001") {
                    mesh.setVisible(true);
                }
            }
        }
    }
}

BaseModel* GizmoElement::testSelection(Camera& camera, size_t width, size_t height,
                                       std::pair<size_t, size_t> mouseCoord) {
    auto models = {center, z, y, x};
    return testIntersection2(camera, width, height, mouseCoord, models);
}

void GizmoElement::moveTo(const glm::vec3 position) {
    center->moveTo(position);

    x->moveTo(position);
    y->moveTo(position);
    z->moveTo(position);
}

void GizmoElement::onMouseClick(MouseEvent event) {
    auto click = std::get<Click>(event);
    auto app = reinterpret_cast<Application*>(glfwGetWindowUserPointer(click.window));

    if (app == nullptr || !app->mEditor->mEditorActive) {
        return;
    }
    if (click.click == GLFW_MOUSE_BUTTON_LEFT) {
        if (click.action == GLFW_PRESS) {
            if (mSelectedPart == center || mSelectedPart == x || mSelectedPart == y || mSelectedPart == z) {
                mIsLocked = true;
                mStartingCoordinate = {click.xPos, click.yPos};
                starting_touch = true;
                std::cout << "Gizmo is locked in event handlerln " << click.click << std::endl;

                // Disable cursor when dragging gizmo
                glfwSetInputMode(click.window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
                if (glfwRawMouseMotionSupported()) glfwSetInputMode(click.window, GLFW_RAW_MOUSE_MOTION, GLFW_TRUE);

                return;
            }

            if (app->mSelectedModel != nullptr) {
                if (z != nullptr && x != nullptr && y != nullptr && GizmoElement::center != nullptr) {
                    GizmoElement::setGizmoVisibility(true);
                    auto [min, max] = app->mSelectedModel->getWorldSpaceAABB();
                    auto center = (min + max) / glm::vec3{2.0f};
                    GizmoElement::moveTo(center);
                } else {
                    std::cout << "Couldnt find the gizmo model " << app->mSelectedModel->getName() << std::endl;
                }
            }
        } else if (click.action == GLFW_RELEASE) {
            GizmoElement::mIsLocked = false;
            starting_touch = false;
            // Engabling mouse cursor when dragging is over
            glfwSetInputMode(click.window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            if (glfwRawMouseMotionSupported()) glfwSetInputMode(click.window, GLFW_RAW_MOUSE_MOTION, GLFW_FALSE);
        }
    }
}

glm::vec3 calculateScale(const glm::mat4 viewProj, const glm::vec3& axis, const glm::vec2& screenMoveVector,
                         float divisionFactor) {
    auto projected_vec = worldToClip(viewProj, axis);
    auto drag_vec = screenMoveVector;
    drag_vec *= glm::vec2(1, -1);
    drag_vec = glm::normalize(drag_vec);
    auto drag_effect = glm::dot(drag_vec, glm::vec2(projected_vec));
    auto drag_len = glm::length(screenMoveVector) / divisionFactor;
    glm::vec3 d{drag_effect * drag_len};
    // d *= GizmoElement::mKeyModifier == 1 ? glm::vec3{1.0} : axis;
    d *= axis;
    d += glm::vec3{1.0f};
    return d;
}

// template <typename T>
std::optional<glm::vec3> processGizmoMove(float scalar, const glm::vec3& pos, Camera& camera, Move& move, size_t width,
                                          size_t height) {
    bool happend = false;
    glm::vec3 move_data;
    if (GizmoElement::mSelectedPart == GizmoElement::x) {
        // a hypo YZ wall  orthogonal to axis X to capture moves along X on a plane
        auto [_, data] = testIntersectionWithBox(camera, width, height, {move.xPos, move.yPos},
                                                 {-scalar, pos.y, -scalar},     // wall min
                                                 {scalar, pos.y + 1.0, scalar}  // wall max
        );
        move_data = std::move(data);
        happend = true;
    } else if (GizmoElement::mSelectedPart == GizmoElement::y) {
        // a hypo XZ wall  orthogonal to axis Y to capture moves along Y on a plane
        auto [_, data] = testIntersectionWithBox(camera, width, height, {move.xPos, move.yPos},
                                                 {pos.x, -scalar, -scalar},   // wall min
                                                 {pos.x + 1, scalar, scalar}  // wall max
        );
        move_data = std::move(data);
        happend = true;
    } else if (GizmoElement::mSelectedPart == GizmoElement::z) {
        // a hypo XY wall  orthogonal to axis Z to capture moves along Z on a plane
        auto [_, data] = testIntersectionWithBox(camera, width, height, {move.xPos, move.yPos},
                                                 {-scalar, pos.y, -scalar},     // wall min
                                                 {scalar, pos.y + 1.0, scalar}  // wall max
        );
        move_data = std::move(data);
        happend = true;
    }
    if (happend) {
        auto& which_gizmo = GizmoElement::mSelectedPart;
        glm::vec3 new_pos = {
            which_gizmo == GizmoElement::x ? move_data.x : pos.x,
            which_gizmo == GizmoElement::y ? move_data.y : pos.y,
            which_gizmo == GizmoElement::z ? move_data.z : pos.z,
        };
        return new_pos;
    }
    return std::nullopt;
}

std::optional<glm::vec3> processGizmoMove2(const glm::vec3& pos, Camera& camera, Move& move
                                           /*, size_t width,size_t height, KeyboardKey modifier*/) {
    glm::vec3 movement_vec{};
    auto& start = GizmoElement::mStartingCoordinate;
    if (starting_touch) {
        starting_touch = false;
        starting_pos = pos;
        starting_coord = {move.xPos, move.yPos};
        return movement_vec;
    }
    auto& cam = camera;
    glm::mat4 view_proj = cam.getProjection() * cam.getView();
    glm::vec2 drag_vec = glm::vec2(move.xPos, move.yPos) - start;

    if (GizmoElement::mSelectedPart == GizmoElement::x) {
        glm::vec3 factor = calculateScale(view_proj, glm::vec3{1.0, 0.0, 0.0}, drag_vec, 100.0) - 1.0f;
        movement_vec = factor;
    } else if (GizmoElement::mSelectedPart == GizmoElement::y) {
        glm::vec3 factor = calculateScale(view_proj, glm::vec3{0.0, 1.0, 0.0}, drag_vec, 100.0) - 1.0f;
        movement_vec = factor;
    } else if (GizmoElement::mSelectedPart == GizmoElement::z) {
        glm::vec3 factor = calculateScale(view_proj, glm::vec3{0.0, 0.0, 1.0}, drag_vec, 100.0) - 1.0f;
        movement_vec = factor;
    }
    return starting_pos + movement_vec;
}

void GizmoElement::onMouseMove(MouseEvent event) {
    auto move = std::get<Move>(event);
    auto that = reinterpret_cast<Application*>(glfwGetWindowUserPointer(move.window));

    auto [width, height] = that->getWindowSize();
    auto intersected_gizmo = GizmoElement::testSelection(that->getCamera(), width, height, {move.xPos, move.yPos});

    auto& editor_selected = that->mEditor->mSelectedObject;

    // If no Gizmo handle is selected, set the Intersected one as selected gizmo part
    if (!GizmoElement::mIsLocked) {
        if (intersected_gizmo != nullptr) {
            if (GizmoElement::mSelectedPart != nullptr) {
                GizmoElement::mSelectedPart->selected(false);
            }
            GizmoElement::mSelectedPart = intersected_gizmo;
            GizmoElement::mSelectedPart->selected(true);
        } else {
            if (GizmoElement::mSelectedPart != nullptr) {
                GizmoElement::mSelectedPart->selected(false);
                GizmoElement::mSelectedPart = nullptr;
            }
        }
    } else if (GizmoElement::mSelectedPart != nullptr) {  // If gizmo handle is already selected, start modifying
        if (GizmoElement::mMode == GizmoModeTranslation) {
            glm::vec3 final_pos = glm::vec3(0.0);
            if (std::holds_alternative<BaseModel*>(editor_selected)) {
                BaseModel* selected_entity = std::get<BaseModel*>(editor_selected);
                auto& pos = selected_entity->mTransform.getPosition();
                // auto new_pos = processGizmoMove(100, pos, that->getCamera(), move, width, height);
                auto new_pos = processGizmoMove2(pos, that->getCamera(), move);
                if (new_pos.has_value()) {
                    selected_entity->moveTo(new_pos.value());
                    auto [min, max] = selected_entity->getWorldSpaceAABB();
                    final_pos = (max + min) / glm::vec3{2.0};
                }

            } else if (std::holds_alternative<physics::BoxCollider*>(editor_selected)) {
                physics::BoxCollider* selected_entity = std::get<physics::BoxCollider*>(editor_selected);
                auto& pos = selected_entity->mCenter;
                auto new_pos = processGizmoMove(100, pos, that->getCamera(), move, width, height);
                if (new_pos.has_value()) {
                    selected_entity->mCenter = new_pos.value();
                    final_pos = selected_entity->mCenter;
                }
            } else if (std::holds_alternative<DebugBox*>(editor_selected)) {
                DebugBox* selected_entity = std::get<DebugBox*>(editor_selected);
                auto& pos = selected_entity->center;
                auto new_pos = processGizmoMove(100, pos, that->getCamera(), move, width, height);
                if (new_pos.has_value()) {
                    selected_entity->center = new_pos.value();
                    final_pos = selected_entity->center;
                    selected_entity->update();
                }
            } else if (std::holds_alternative<Light*>(editor_selected)) {
                auto* selected_entity = std::get<Light*>(editor_selected);
                auto& pos = selected_entity->mPosition;
                auto new_pos = processGizmoMove(100, pos, that->getCamera(), move, width, height);
                if (new_pos.has_value()) {
                    selected_entity->mPosition = glm::vec4(new_pos.value(), 0.0);
                    final_pos = selected_entity->mPosition;
                    // LightManager::getInstance()->update();
                }
            } else if (std::holds_alternative<SingleInstance>(editor_selected)) {
                auto ins = std::get<SingleInstance>(editor_selected);
                auto& pos = ins.instance->mPositions[ins.idx];
                auto new_pos = processGizmoMove(100, pos, that->getCamera(), move, width, height);
                if (new_pos.has_value()) {
                    pos = glm::vec4(new_pos.value(), 0.0);
                    ins.moveTo(pos);
                    final_pos = pos;
                }
            }

            GizmoElement::moveTo(final_pos);
        } else if (GizmoElement::mMode == GizmoModeScale) {
            if (std::holds_alternative<BaseModel*>(editor_selected)) {
                BaseModel* selected_entity = std::get<BaseModel*>(editor_selected);
                auto& start = GizmoElement::mStartingCoordinate;
                if (starting_touch) {
                    starting_touch = false;
                    starting_scale = selected_entity->mTransform.mScale;
                    return;
                }
                auto& cam = that->mCamera;
                glm::mat4 view_proj = cam.getProjection() * cam.getView();
                glm::vec2 drag_vec = glm::vec2(move.xPos, move.yPos) - start;
                // If center handle is selected, we will apply the calculated scale factor by multiplication
                // s * (xs,ys,zs)
                if (mSelectedPart == GizmoElement::center) {
                    auto [window_width, window_height] = that->getWindowSize();

                    glm::vec3 scale{0.0};
                    if (move.xPos >= start.x) {
                        auto diff = abs((float)(move.xPos - start.x) / window_width);
                        scale = glm::vec3{1.0f + diff};
                    } else {
                        auto diff = (float)(std::abs(move.xPos - start.x)) / window_width;
                        scale = std::max(0.0f, (1.0f - diff)) * starting_scale;
                        scale = glm::vec3{1.0};
                    }
                    selected_entity->scale(starting_scale * scale);
                }  // Only the selected axis will be scaled
                else if (mSelectedPart == GizmoElement::x) {
                    glm::vec3 factor = calculateScale(view_proj, glm::vec3{1.0, 0.0, 0.0}, drag_vec, 100.0);
                    auto axis_factor = starting_scale * factor;
                    if (mKeyModifier == KeyboardKey_LSHIFT) {
                        axis_factor = glm::vec3{glm::length(starting_scale * factor)};
                    }
                    selected_entity->scale(axis_factor);

                } else if (mSelectedPart == GizmoElement::y) {
                    glm::vec3 factor = calculateScale(view_proj, glm::vec3{0.0, 1.0, 0.0}, drag_vec, 100.0);
                    auto axis_factor = starting_scale * factor;
                    if (mKeyModifier == KeyboardKey_LSHIFT) {
                        axis_factor = glm::vec3{glm::length(starting_scale * factor)};
                    }
                    selected_entity->scale(axis_factor);
                } else if (mSelectedPart == GizmoElement::z) {
                    glm::vec3 factor = calculateScale(view_proj, glm::vec3{0.0, 0.0, 1.0}, drag_vec, 100.0);
                    auto axis_factor = starting_scale * factor;
                    if (mKeyModifier == KeyboardKey_LSHIFT) {
                        axis_factor = glm::vec3{glm::length(starting_scale * factor)};
                    }
                    selected_entity->scale(axis_factor);
                }
            }
        }
    } else {
        std::cout << "last else\n";
    }
}

struct GizmoModel : public IModel {
        GizmoModel(Application* app) {
            mModel = new Model{};

            mModel
                ->load("gizmo", app,
                       app->getBinaryPathAbsolute() / ".." / RESOURCE_DIR / "gizmo" / "newgiz" / "gizmo_up2.glb",
                       app->getObjectBindGroupLayout())
                .moveTo(glm::vec3{-6.883, 3.048, -1.709})
                .scale(glm::vec3{0.1f});
            mModel->rotate({-90.0f, 0.0, 0.0f}, 0.0f);
            mModel->uploadToGPU(app);
            mModel->mTransform.getLocalTransform();
            mModel->setTransparent(false);

            // if mesh in node animated
            mModel->mGlobalMeshTransformationBuffer.setLabel("global mesh transformations buffer")
                .setSize(20 * sizeof(glm::mat4))
                .setUsage(WGPUBufferUsage_Storage | WGPUBufferUsage_CopyDst)
                .create(&app->getRendererResource());

            const auto& databuffer = mModel->mGlobalMeshTransformationData;
            mModel->mGlobalMeshTransformationBuffer.queueWrite(0, databuffer.data(),
                                                               sizeof(glm::mat4) * databuffer.size());

            mModel->createSomeBinding(app, app->getDefaultTextureBindingData());
            std::cout << "Gizmo has " << mModel->mFlattenMeshes.size() << " Number of Meshes\n";
        }

        Model* getModel() override { return mModel; }
        void onLoad(Application* app, void* params) override {
            (void)params;
            (void)app;
            auto** gizmo_part = static_cast<BaseModel**>(params);
            *gizmo_part = this->mModel;
            this->mModel->setVisible(false);
            (void)gizmo_part;  // Suppress unused variable warning
        };
};

struct GizmoModelY : public IModel {
        GizmoModelY(Application* app) {
            mModel = new Model{};

            mModel
                ->load("gizmo_y", app,
                       app->getBinaryPathAbsolute() / ".." / RESOURCE_DIR / "gizmo" / "newgiz" / "gizmo_y2.glb",
                       app->getObjectBindGroupLayout())
                .moveTo(glm::vec3{-6.883, 3.048, -1.709})
                .scale(glm::vec3{0.1f});
            mModel->rotate({90.0f, 0.0, 0.0f}, 0.0f);
            mModel->uploadToGPU(app);
            mModel->mTransform.getLocalTransform();
            mModel->setTransparent(false);

            // if mesh in node animated
            mModel->mGlobalMeshTransformationBuffer.setLabel("global mesh transformations buffer")
                .setSize(20 * sizeof(glm::mat4))
                .setUsage(WGPUBufferUsage_Storage | WGPUBufferUsage_CopyDst)
                .create(&app->getRendererResource());

            auto& databuffer = mModel->mGlobalMeshTransformationData;
            wgpuQueueWriteBuffer(app->getRendererResource().queue, mModel->mGlobalMeshTransformationBuffer.getBuffer(),
                                 0, databuffer.data(), sizeof(glm::mat4) * databuffer.size());
            mModel->createSomeBinding(app, app->getDefaultTextureBindingData());
        }

        Model* getModel() override { return mModel; }
        void onLoad(Application* app, void* params) override {
            (void)params;
            (void)app;
            auto** gizmo_part = static_cast<BaseModel**>(params);
            *gizmo_part = this->mModel;
            this->mModel->setVisible(false);
        };
};

struct BoneModel : public IModel {
        BoneModel(Application* app) {
            mModel = new Model{};

            mModel
                ->load("bone", app, app->getBinaryPathAbsolute() / ".." / RESOURCE_DIR / "sphere.glb",
                       app->getObjectBindGroupLayout())
                .moveTo(glm::vec3{1, 1, 1})
                .scale(glm::vec3{.01f});
            // mModel->rotate({90.0f, 0.0, 180.0f}, 0.0f);
            mModel->uploadToGPU(app);
            mModel->mTransform.getLocalTransform();
            mModel->setTransparent(false);
            mModel->createSomeBinding(app, app->getDefaultTextureBindingData());
        }

        Model* getModel() override { return mModel; }
        void onLoad(Application* app, void* params) override {
            (void)params;
            (void)app;
            auto** indicator_bone = static_cast<BaseModel**>(params);
            *indicator_bone = this->mModel;

            std::vector<glm::vec3> positions;
            std::vector<glm::vec3> rotations;
            std::vector<glm::vec3> scales;
            std::vector<bool> hasPhysics;
            positions.reserve(5);
            rotations.reserve(5);
            scales.reserve(5);
            hasPhysics.reserve(5);

            for (size_t i = 0; i < 5; i++) {
                positions.emplace_back(glm::vec3{i, i, i});
                rotations.emplace_back(glm::vec3{0.0, 0.0, 0.0});
                scales.emplace_back(glm::vec3{0.9f});
                hasPhysics.emplace_back(false);
            }

            auto* ins = new Instance{
                positions, rotations, scales, hasPhysics, glm::vec4{mModel->min, 1.0f}, glm::vec4{mModel->max, 1.0f},
                {}};

            wgpuQueueWriteBuffer(app->getRendererResource().queue,
                                 app->mInstanceManager->getInstancingBuffer().getBuffer(), 0,
                                 ins->mInstanceBuffer.data(), sizeof(InstanceData) * (ins->mInstanceBuffer.size() - 1));

            mModel->mIndirectDrawArgsBuffer.setLabel(("indirect draw args buffer for bone indicator "))
                .setUsage(WGPUBufferUsage_Storage | WGPUBufferUsage_Indirect | WGPUBufferUsage_CopySrc |
                          WGPUBufferUsage_CopyDst)
                .setSize(sizeof(DrawIndexedIndirectArgs))
                .setMappedAtCraetion()
                .create(&app->getRendererResource());

            auto indirect = DrawIndexedIndirectArgs{0, 0, 0, 0, 0};
            wgpuQueueWriteBuffer(app->getRendererResource().queue, mModel->mIndirectDrawArgsBuffer.getBuffer(), 0,
                                 &indirect, sizeof(DrawIndexedIndirectArgs));

            for (auto& [mat_id, mesh] : mModel->mFlattenMeshes) {
                mesh.mIndirectDrawArgsBuffer.setLabel(("indirect_draw_args_mesh_ " + mModel->getName()).c_str())
                    .setUsage(WGPUBufferUsage_Storage | WGPUBufferUsage_Indirect | WGPUBufferUsage_CopyDst)
                    .setSize(sizeof(DrawIndexedIndirectArgs))
                    .setMappedAtCraetion()
                    .create(&app->getRendererResource());

                std::cout << ")))))))))))) For " << mModel->getName() << &mesh << " Index count is "
                          << static_cast<uint32_t>(mesh.mIndexData.size()) << std::endl;
                auto indirect = DrawIndexedIndirectArgs{static_cast<uint32_t>(mesh.mIndexData.size()), 0, 0, 0, 0};
                wgpuQueueWriteBuffer(app->getRendererResource().queue, mesh.mIndirectDrawArgsBuffer.getBuffer(), 0,
                                     &indirect, sizeof(DrawIndexedIndirectArgs));
            }

            // this needs to be elevated above the buffer update call for instance manager insatnce buffer
            //
            mModel->setInstanced(ins);

            mModel->instance->mOffsetID = app->mInstanceManager->getNewId();
            mModel->mTransform.mObjectInfo.instanceOffsetId = mModel->instance->mOffsetID;

            // wgpuQueueWriteBuffer(app->getRendererResource().queue,
            //                      app->mInstanceManager->getInstancingBuffer().getBuffer(),
            //                      (InstanceManager::MAX_INSTANCE_COUNT * ins->mOffsetID) * sizeof(InstanceData),
            //                      ins->mInstanceBuffer.data(), sizeof(InstanceData) *
            //                      (ins->mInstanceBuffer.size()));
            std::cout << "--------------------Barrier reached ----------------- for tree"
                      << mModel->instance->getInstanceCount() << '\n';
        };
};

;

struct GizmoModelX : public IModel {
        GizmoModelX(Application* app) {
            mModel = new Model{};

            mModel
                ->load("gizmo_x", app,
                       app->getBinaryPathAbsolute() / ".." / RESOURCE_DIR / "gizmo" / "newgiz" / "gizmo_x2.glb",
                       app->getObjectBindGroupLayout())
                .moveTo(glm::vec3{-6.883, 3.048, -1.709})
                .scale(glm::vec3{0.1f});
            mModel->rotate({0.0f, 0.0, 00.0f}, 0.0f);
            mModel->uploadToGPU(app);
            mModel->mTransform.getLocalTransform();
            mModel->setTransparent(false);

            // if mesh in node animated
            mModel->mGlobalMeshTransformationBuffer.setLabel("global mesh transformations buffer")
                .setSize(20 * sizeof(glm::mat4))
                .setUsage(WGPUBufferUsage_Storage | WGPUBufferUsage_CopyDst)
                .create(&app->getRendererResource());

            auto& databuffer = mModel->mGlobalMeshTransformationData;
            wgpuQueueWriteBuffer(app->getRendererResource().queue, mModel->mGlobalMeshTransformationBuffer.getBuffer(),
                                 0, databuffer.data(), sizeof(glm::mat4) * databuffer.size());
            mModel->createSomeBinding(app, app->getDefaultTextureBindingData());
        }

        Model* getModel() override { return mModel; }
        void onLoad(Application* app, void* params) override {
            (void)params;
            (void)app;
            auto** gizmo_part = static_cast<BaseModel**>(params);
            *gizmo_part = this->mModel;
            this->mModel->setVisible(false);
        };
};

struct GizmoModelCenter : public IModel {
        GizmoModelCenter(Application* app) {
            mModel = new Model{};

            mModel
                ->load("gizmo_center", app,
                       app->getBinaryPathAbsolute() / ".." / RESOURCE_DIR / "gizmo" / "newgiz" / "gizmo_center.glb",
                       app->getObjectBindGroupLayout())
                .moveTo(glm::vec3{-6.883, 3.048, -1.709})
                .scale(glm::vec3{0.01f});
            mModel->rotate({0.0f, 90.0, 0.0f}, 0.0f);
            // mModel->rotate({90.0f, 0.0, 180.0f}, 0.0f);
            mModel->uploadToGPU(app);
            mModel->mTransform.getLocalTransform();
            mModel->setTransparent(false);

            // if mesh in node animated
            mModel->mGlobalMeshTransformationBuffer.setLabel("global mesh transformations buffer")
                .setSize(20 * sizeof(glm::mat4))
                .setUsage(WGPUBufferUsage_Storage | WGPUBufferUsage_CopyDst)
                .create(&app->getRendererResource());

            auto& databuffer = mModel->mGlobalMeshTransformationData;
            wgpuQueueWriteBuffer(app->getRendererResource().queue, mModel->mGlobalMeshTransformationBuffer.getBuffer(),
                                 0, databuffer.data(), sizeof(glm::mat4) * databuffer.size());

            mModel->createSomeBinding(app, app->getDefaultTextureBindingData());
        }

        Model* getModel() override { return mModel; }
        void onLoad(Application* app, void* params) override {
            (void)params;
            (void)app;
            auto** gizmo_part = static_cast<BaseModel**>(params);
            *gizmo_part = this->mModel;
            this->mModel->setVisible(false);
        };
};

REGISTER_MODEL("gizmo", GizmoModel, Visibility_Editor, &GizmoElement::z);
REGISTER_MODEL("gizmo_x", GizmoModelX, Visibility_Editor, &GizmoElement::x);
REGISTER_MODEL("gizmo_y", GizmoModelY, Visibility_Editor, &GizmoElement::y);
REGISTER_MODEL("gizmo_center", GizmoModelCenter, Visibility_Editor, &GizmoElement::center);
// REGISTER_MODEL("bone", BoneModel, Visibility_Editor, &Editor::BoneIndicator);

Editor::Editor(Application* app) : mApp(app) {
    GizmoElement::setGizmoVisibility(false);
    // GizmoElement::setGizmoModel(GizmoModeTranslation);

    boneDebugLines = mApp->mLineEngine->create(generateBox(), glm::mat4{1.0}, {0.9, 0.1, 0.1}).updateVisibility(false);
    boneDebugLinesGreen =
        mApp->mLineEngine->create(generateBox(), glm::mat4{1.0}, {0.0, 0.9, 0.1}).updateVisibility(false);
}

void Editor::showBoneAt(const glm::mat4& transformation) {
    auto [trans, scale, rot] = decomposeTransformation(transformation);
    BoneIndicator->moveTo(trans);
    // BoneIndicator->scale(scale);
    BoneIndicator->rotate(rot);
}

Screen::Screen() {}

void Screen::initialize(Application* app) {
    Screen::instance().mApp = app;
    auto& input_manager = InputManager::instance();
    input_manager.mMouseMoveListeners.push_back(&Screen::instance());
    input_manager.mMouseButtonListeners.push_back(&Screen::instance());
    input_manager.mMouseScrollListeners.push_back(&Screen::instance());
    input_manager.mKeyListener.push_back(&Screen::instance());
}

Screen& Screen::instance() {
    static Screen instance;
    return instance;
}

void Screen::onMouseMove(MouseEvent event) {
    auto move = std::get<Move>(event);
    auto that = reinterpret_cast<Application*>(glfwGetWindowUserPointer(move.window));

    mApp = that;

    if (mApp == nullptr || GizmoElement::mIsLocked || !mApp->mEditor->mEditorActive) {
        return;
    }

    auto& camera = that->getCamera();
    auto& input = InputManager::instance();

    DragState& drag_state = camera.getDrag();
    if (drag_state.active) {
        camera.processMouse(move.xPos, move.yPos);
    }

    auto [window_width, window_height] = mApp->getWindowSize();
    if (move.yPos <= 0) {
        // x = move.xPos;
        // y = window_height - 1;
        input.setCursorPosition(move.window, move.xPos, window_height - 1);
        camera.updateCursor(move.xPos, window_height - 1);
    } else if (move.yPos > window_height - 20) {
        // x = move.xPos;
        // y = 1;
        input.setCursorPosition(move.window, move.xPos, 1);
        camera.updateCursor(move.xPos, 1);
    } else {
        // y = move.yPos;
        // x = move.xPos;
    }
    if (move.xPos <= 0) {
        // x = window_width - 1;
        // y = move.yPos;
        input.setCursorPosition(move.window, window_width - 1, move.yPos);
        camera.updateCursor(window_width - 1, move.yPos);
    } else if (move.xPos >= window_width - 1) {
        // x = 1;
        // y = move.yPos;
        input.setCursorPosition(move.window, 1, move.yPos);
        camera.updateCursor(1, move.yPos);
    } else {
        // y = move.yPos;
        // x = move.xPos;
    }
    // input.setCursorPosition(move.window, x, y);
    // camera.updateCursor(x, y);
}

void Screen::onMouseClick(MouseEvent event) {
    auto click = std::get<Click>(event);
    mApp = reinterpret_cast<Application*>(glfwGetWindowUserPointer(click.window));

    if (mApp == nullptr || !mApp->mEditor->mEditorActive) {
        return;
    }

    DragState& drag_state = mApp->getCamera().getDrag();

    if (click.click == GLFW_MOUSE_BUTTON_LEFT) {
        // calculating the NDC for x and y
        auto [w_width, w_height] = mApp->getWindowSize();
        double xpos, ypos;
        glfwGetCursorPos(click.window, &xpos, &ypos);

        if (click.action == GLFW_PRESS) {
            if (GizmoElement::mSelectedPart == GizmoElement::center || GizmoElement::mSelectedPart == GizmoElement::x ||
                GizmoElement::mSelectedPart == GizmoElement::y || GizmoElement::mSelectedPart == GizmoElement::z) {
                GizmoElement::mIsLocked = true;
                return;
            }
            auto intersected_model = testIntersection(
                mApp->getCamera(), w_width, w_height, {xpos, ypos},
                ModelRegistry::instance().getLoadedModel(ModelVisibility::Visibility_User), {&mApp->debugbox});
            if (!std::holds_alternative<std::monostate>(intersected_model)) {
                if (std::holds_alternative<BaseModel*>(intersected_model)) {
                    if (mApp->mSelectedModel) {
                        mApp->mSelectedModel->selected(false);
                    }
                    mApp->mSelectedModel = std::get<BaseModel*>(intersected_model);
                    mApp->mSelectedModel->selected(true);
                    mApp->mEditor->mSelectedObject = mApp->mSelectedModel;
                } else if (std::holds_alternative<DebugBox*>(intersected_model)) {
                    mApp->mEditor->mSelectedObject = std::get<DebugBox*>(intersected_model);
                } else if (std::holds_alternative<Light*>(intersected_model)) {
                    mApp->mEditor->mSelectedObject = std::get<Light*>(intersected_model);
                } else if (std::holds_alternative<SingleInstance>(intersected_model)) {
                    mApp->mEditor->mSelectedObject = std::get<SingleInstance>(intersected_model);
                }
                auto& editor_selected = mApp->mEditor->mSelectedObject;

                if (std::holds_alternative<BaseModel*>(editor_selected)) {
                    if (GizmoElement::z != nullptr && GizmoElement::x != nullptr && GizmoElement::y != nullptr &&
                        GizmoElement::center != nullptr) {
                        auto [min, max] = std::get<BaseModel*>(editor_selected)->getWorldSpaceAABB();
                        auto center = (min + max) / glm::vec3{2.0f};
                        GizmoElement::moveTo(center);
                    } else {
                        std::cout << "Couldnt find the gizmo model " << mApp->mSelectedModel->getName() << std::endl;
                    }
                } else if (std::holds_alternative<Light*>(editor_selected)) {
                    auto* light = std::get<Light*>(intersected_model);
                    GizmoElement::moveTo(light->mPosition);
                } else if (std::holds_alternative<DebugBox*>(editor_selected)) {
                    auto* box = std::get<DebugBox*>(intersected_model);
                    GizmoElement::moveTo(box->center);
                } else if (std::holds_alternative<SingleInstance>(editor_selected)) {
                    auto ins = std::get<SingleInstance>(intersected_model);
                    std::cout << "Also here\n";
                    GizmoElement::moveTo(ins.instance->mPositions[ins.idx]);
                }
            }
        }
    } else if (click.click == GLFW_MOUSE_BUTTON_RIGHT) {
        // if (click.isMouseDoubleClicked) {
        //     if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Right)) {
        //         ImGui::OpenPopup("MyContextMenu");
        //     }
        //
        //     if (ImGui::BeginPopup("MyContextMenu")) {
        //         ImGui::Text("Options");
        //         ImGui::Separator();
        //         if (ImGui::MenuItem("Delete")) { /* ... */
        //         }
        //         if (ImGui::MenuItem("Rename")) { /* ... */
        //         }
        //         ImGui::EndPopup();
        //     }
        switch (click.action) {
            case GLFW_PRESS: {
                drag_state.active = true;
                drag_state.firstMouse = true;
                break;
            }
            case GLFW_RELEASE: {
                drag_state.active = false;
                drag_state.firstMouse = false;
                /*if (mSelectedModel != nullptr) {*/
                /*    mSelectedModel->selected(false);*/
                /*    mSelectedModel = nullptr;*/
                /*}*/
                break;
            }
        }
    }
}

void Screen::onMouseScroll(MouseEvent event) {
    auto scroll = std::get<Scroll>(event);
    mApp = reinterpret_cast<Application*>(glfwGetWindowUserPointer(scroll.window));
    if (mApp != nullptr) mApp->getCamera().processScroll(scroll.yOffset);
}

void Screen::onKey(KeyEvent event) {
    auto key = std::get<Keyboard>(event);

    mApp = reinterpret_cast<Application*>(glfwGetWindowUserPointer(key.window));
    mApp->getCamera().processInput(key.key, key.scancode, key.action, key.mods);

    if (GLFW_KEY_KP_0 == key.key && GLFW_PRESS == key.action) {
    } else if (GLFW_KEY_KP_1 == key.key && GLFW_PRESS == key.action) {
        // look_as_light = !look_as_light;

    } else if (GLFW_KEY_KP_2 == key.key && key.action == GLFW_PRESS) {
    } else if (GLFW_KEY_KP_3 == key.key && key.action == GLFW_PRESS) {
    } else if (GLFW_KEY_ESCAPE == key.key && key.action == GLFW_PRESS) {
        std::cout << "escaped pressed!\n";
        auto& is_active = mApp->mEditor->mEditorActive;
        is_active = !is_active;
        GizmoElement::setGizmoVisibility(is_active);

        if (!is_active) {
            glfwSetInputMode(key.window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
            if (glfwRawMouseMotionSupported()) glfwSetInputMode(key.window, GLFW_RAW_MOUSE_MOTION, GLFW_TRUE);
        } else {
            glfwSetInputMode(key.window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            if (glfwRawMouseMotionSupported()) glfwSetInputMode(key.window, GLFW_RAW_MOUSE_MOTION, GLFW_FALSE);
        }
    } else if (GLFW_KEY_Q == key.key && key.action == GLFW_PRESS && mApp->mEditor->mEditorActive) {
        GizmoElement::setGizmoModel(GizmoModeScale);
    } else if (GLFW_KEY_R == key.key && key.action == GLFW_PRESS && mApp->mEditor->mEditorActive) {
        GizmoElement::setGizmoModel(GizmoModeRotation);
    } else if (GLFW_KEY_G == key.key && key.action == GLFW_PRESS && mApp->mEditor->mEditorActive) {
        GizmoElement::setGizmoModel(GizmoModeTranslation);
    } else if (GLFW_KEY_LEFT_SHIFT == key.key && mApp->mEditor->mEditorActive) {
        if (key.action == GLFW_PRESS) {
            GizmoElement::mKeyModifier = KeyboardKey_LSHIFT;
        } else {
            GizmoElement::mKeyModifier = KeyboardKey_NONE;
        }
    }
}
