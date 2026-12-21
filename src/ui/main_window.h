#pragma once

#include <windows.h>

#include <cstddef>
#include <optional>
#include <string>

#include "commands/equipment_command.h"
#include "commands/pipe_command.h"
#include "core/config.h"
#include "io/project.h"
#include "geometry/scene_meshes.h"
#include "model/scene.h"
#include "render/renderer.h"
#include "ui/caption_buttons.h"
#include "ui/command_line.h"
#include "ui/project_dialog.h"
#include "ui/ribbon.h"
#include "ui/settings_dialog.h"
#include "ui/window_frame.h"
#include "view/camera.h"
#include "view/camera_controller.h"

// The application window: receives Windows messages and passes each one to
// the part that handles it (frame, window buttons, ribbon, command line,
// camera, commands, renderer).
class MainWindow {
public:
    explicit MainWindow(AppConfig& config);
    MainWindow(const MainWindow&) = delete;
    MainWindow& operator=(const MainWindow&) = delete;

    // Creates and shows the window. Returns false on failure.
    bool Create(HINSTANCE instance, int showCommand);

private:
    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT message, WPARAM wParam, LPARAM lParam);

    bool OnCreate();
    void OnSize(WPARAM kind, int width, int height);
    void OnPaint();
    LRESULT OnNcHitTest(LPARAM lParam);
    void OnCaptionHover(CaptionButton button);
    bool OnCaptionPress(WPARAM hitCode);
    bool OnCaptionRelease(WPARAM hitCode);
    void OnMouseMove(int x, int y);
    void OnLeftDown(int x, int y);
    void OnLeftUp(int x, int y);
    bool OnKeyDown(WPARAM key);
    void OnChar(wchar_t character);
    // A letter key: runs the action it stands for, if any.
    void OnShortcut(wchar_t letter);
    // Enter, the space bar and the right mouse button all mean "Enter".
    void OnEnter();
    void RunCommand(const std::wstring& name);
    void StartPipe();
    void StartEquipment();
    void PlaceEquipment();
    void ShowIso();
    void ListSelection();
    // Uses what was typed as a point of the running command.
    bool EnterPoint(const std::wstring& text);
    void ApplySettings();
    void OnSettingsResult(SettingsDialog::Result result);
    // --- Project: the folder the model is saved in ---
    void NewProject();
    void OpenProjectFromDisk();
    // Writes the model in the project. Without a project yet, opens the
    // Project Setup window instead. Returns true when the model is on disk.
    bool SaveProject();
    // Reads a project file and its model. Leaves everything as it was on failure.
    bool LoadProjectFile(const std::wstring& file);
    // To call after scene_ was replaced as a whole.
    void ResetModelState();
    void RememberProject();
    // Asks what to do with unsaved changes. Returns false to stay as we are.
    bool ConfirmDiscard();
    void OnProjectResult(ProjectDialog::Result result);
    bool Modified() const { return scene_.Revision() != savedRevision_; }
    std::wstring Title() const;
    // True while a window drawn over the view takes the mouse and keyboard.
    bool ModalOpen() const { return settings_.IsOpen() || projectDialog_.IsOpen(); }
    bool CommandActive() const {
        return pipeCommand_.Active() || equipmentCommand_.Active() || pickingIsoLine_;
    }
    void EraseSelection();
    void ZoomExtents();
    void LookFrom(double yawDegrees, double pitchDegrees);
    std::wstring Prompt() const;
    bool InView(int x, int y) const { return controller_.GetViewport().Contains(x, y); }
    void TrackCommandCursor(int x, int y);
    void FinishPipe();
    void Select(std::optional<std::size_t> object);
    void OnMiddleButtonDown(WPARAM wParam, LPARAM lParam);
    void OnMouseWheel(WPARAM wParam, LPARAM lParam);
    void Redraw();

    AppConfig& config_;  // its settings change in the Options window
    HWND hwnd_ = nullptr;
    WindowFrame frame_;
    CaptionButtons buttons_;
    Ribbon ribbon_;
    CommandLine commandLine_;
    SettingsDialog settings_;
    ProjectDialog projectDialog_;
    std::optional<Project> project_;  // empty: the model belongs to no project yet
    // True when the Project Setup window was opened by Save: the new project
    // receives the current model instead of starting empty.
    bool keepModel_ = false;
    unsigned long long savedRevision_ = 0;  // scene_.Revision() at the last save
    bool fitPending_ = false;  // show the whole model once the view has a size
    std::wstring lastCommand_;  // repeated by Enter on an empty command line
    bool trackingLeave_ = false;  // asked Windows to tell when the mouse leaves
    Scene scene_;
    SceneMeshes meshes_;  // triangles of the objects of scene_, kept for reuse
    std::optional<std::size_t> selected_;  // position in scene_.Objects()
    PipeCommand pipeCommand_;
    std::wstring pipeSize_;      // name of the size new lines are drawn in
    int nextLineNumber_ = 1;     // for the tag of the next line
    // The line whose isometric drawing covers the view, if any.
    std::optional<PipeData> isoSheet_;
    // True while PLANTQUICKISO waits for a click on the line to draw.
    bool pickingIsoLine_ = false;
    EquipmentCommand equipmentCommand_;
    POINT lastCursor_ = {};  // last known position of the mouse in the window
    Renderer renderer_;
    OrbitCamera camera_;
    CameraController controller_;
};
