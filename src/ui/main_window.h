#pragma once

#include <windows.h>

#include <atomic>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "account/idem_account.h"
#include "commands/equipment_command.h"
#include "commands/pipe_command.h"
#include "commands/steel_command.h"
#include "core/config.h"
#include "io/project.h"
#include "geometry/scene_meshes.h"
#include "model/scene.h"
#include "render/renderer.h"
#include "ui/account_button.h"
#include "ui/caption_buttons.h"
#include "ui/command_line.h"
#include "ui/sheet_window.h"
#include "ui/login_dialog.h"
#include "ui/profile_dialog.h"
#include "ui/project_dialog.h"
#include "ui/project_manager.h"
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
    // Structural steel (the Structure tab): beams, columns, plates, stiffeners.
    void StartSteel(SteelCommand::Mode mode);
    // The drawings of the steel of the model, in their window.
    void ShowAssemblySheet();
    // Asks for the file of a laser scan (.rcs) and shows its points behind the model.
    void AttachScan();
    std::wstring AskScanFile();
    void ImportScan(const std::wstring& path);
    // Reads a scan and shows it, moved by "offset". False when it cannot be read.
    bool LoadScan(const std::wstring& path, Vec3 offset);
    // The scan of a project is not in its model: a file beside it names the
    // file of the scan and where it was moved to.
    std::wstring ScanLinkFile() const;
    void SaveScanLink() const;
    void LoadScanLink();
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
    // The Project Manager: the list of projects IdeCAD starts on.
    void ShowProjectManager();
    void OnManagerResult(ProjectManager::Result result);
    // Opens a project chosen in the manager. Says why in the manager on failure.
    void OpenFromManager(const std::wstring& file);
    bool Modified() const { return scene_.Revision() != savedRevision_; }
    std::wstring Title() const;
    // True while a window drawn over the view takes the mouse and keyboard.
    bool ModalOpen() const {
        return settings_.IsOpen() || projectDialog_.IsOpen() || loginDialog_.IsOpen() ||
               profileDialog_.IsOpen() || projectManager_.IsOpen();
    }
    // The account button answers the mouse unless another window covers it.
    bool AccountReachable() const {
        return !settings_.IsOpen() && !projectDialog_.IsOpen() && !profileDialog_.IsOpen();
    }
    // --- Account: IdeCAD is used signed in with an Idem account ---
    // Shows the Sign in window; a token kept from the last run is checked first.
    void BeginSession();
    // Opens the sign-in page of the Idem Prefa site in the browser and waits
    // for it to come back (see account/browser_sign_in.h).
    void StartSignIn();
    void CancelSignIn();
    // Asks the server on another thread; the answer comes back as a message.
    void RunAuth(std::function<AuthResult()> request);
    // "request" is the number RunAuth gave: an answer to a request that was
    // given up since is ignored.
    void OnAuthDone(unsigned request, const AuthResult& result);
    void OnLoginResult(LoginDialog::Result result);
    void OnAccountAction(AccountButton::Action action);
    // The Profile window: who is signed in, where, and until when.
    void ShowProfile();
    void OnProfileResult(ProfileDialog::Result result);
    void SignOut();
    // Forgets the account and shows the Sign in window again.
    void EndSession(const std::wstring& notice);
    bool CommandActive() const {
        return pipeCommand_.Active() || equipmentCommand_.Active() || steelCommand_.Active() ||
               pickingIsoLine_;
    }
    void EraseSelection();
    void ZoomExtents();
    void LookFrom(double yawDegrees, double pitchDegrees);
    std::wstring Prompt() const;
    bool InView(int x, int y) const { return controller_.GetViewport().Contains(x, y); }
    void TrackCommandCursor(int x, int y);
    // Changes when what a running command previews changes.
    unsigned long long CommandRevision() const {
        return pipeCommand_.Revision() + equipmentCommand_.Revision() + steelCommand_.Revision();
    }
    void FinishPipe();
    void Select(std::optional<std::size_t> object);
    // Selects what a rectangle of the view holds: only what is whole in it
    // ("window", dragged to the right) or all it touches ("crossing", to the left).
    void SelectBox(POINT from, POINT to);
    void MoveSelectionTo(int x, int y);
    void EndMove(bool keep);
    void OnMiddleButtonDown(WPARAM wParam, LPARAM lParam);
    // Moving the view from the keyboard: turning by angles in degrees,
    // sliding by parts of the view, zooming by a factor on its middle.
    void TurnView(double yawDegrees, double pitchDegrees);
    void SlideView(double right, double up);
    void ZoomView(double factor);
    // Frames the selected object, or everything when nothing is selected.
    void ZoomSelection();
    void ShowNavigationHelp();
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
    ProjectManager projectManager_;
    LoginDialog loginDialog_;
    ProfileDialog profileDialog_;
    long long sessionEnds_ = 0;  // when the token runs out, in seconds since 1970
    AccountButton account_;  // top-right corner: "Sign in", or who is signed in
    unsigned authRequest_ = 0;  // number of the last request sent to the server
    // Set to true to make the thread that waits for the browser give up.
    std::shared_ptr<std::atomic<bool>> signInCancelled_;
    std::optional<IdemUser> user_;  // empty: nobody is signed in
    std::string token_;             // the token of the session, shown to the server
    std::optional<Project> project_;  // empty: the model belongs to no project yet
    // True when the Project Setup window was opened by Save: the new project
    // receives the current model instead of starting empty.
    bool keepModel_ = false;
    std::wstring pendingScan_;  // scan the project being created starts with
    unsigned long long savedRevision_ = 0;  // scene_.Revision() at the last save
    bool fitPending_ = false;  // show the whole model once the view has a size
    std::wstring lastCommand_;  // repeated by Enter on an empty command line
    bool trackingLeave_ = false;  // asked Windows to tell when the mouse leaves
    // The right button: pressed and released in place it means Enter,
    // dragged it turns the view.
    bool rightDown_ = false;
    POINT rightFrom_ = {};
    Scene scene_;
    SceneMeshes meshes_;  // triangles of the objects of scene_, kept for reuse
    std::optional<std::size_t> selected_;  // position in scene_.Objects(): the first selected
    std::vector<std::size_t> selection_;   // all the selected objects, in order
    // A selection rectangle: the left button went down on the view, and
    // has moved since ("boxing_").
    bool boxDown_ = false;
    bool grabDown_ = false;   // the button went down on a selected object
    bool grabbing_ = false;   // ... and the mouse moved: the selection follows it
    Vec3 moveApplied_;        // how far the selection was moved so far
    bool boxing_ = false;
    POINT boxFrom_ = {};
    POINT boxTo_ = {};
    PipeCommand pipeCommand_;
    std::wstring pipeSize_;      // name of the size new lines are drawn in
    int nextLineNumber_ = 1;     // for the tag of the next line
    // The window of the isometric drawing of a line, beside this one.
    SheetWindow isoWindow_;
    PointCloud scan_;  // the laser scan shown behind the model, if any
    SheetWindow assemblyWindow_;  // the assembly sheets of the steel
    // True while PLANTQUICKISO waits for a click on the line to draw.
    bool pickingIsoLine_ = false;
    // DIST: true while two points to measure between are being clicked;
    // the first one once it is.
    bool measuring_ = false;
    std::optional<Vec3> measureFrom_;
    // SCANMOVE: the same, for the point of the scan to move and where to.
    bool movingScan_ = false;
    bool movingParts_ = false;
    bool loading_ = false;        // a progress bar is shown over the window
    float loadingDone_ = 0.0f;    // 0 to 1
    std::wstring loadingText_;
    bool valving_ = false;                 // PLANTVALVE: a valve where a line is clicked
    COLORREF pipeColor_ = RGB(0xA3, 0x94, 0xD6);  // of new lines
    bool linking_ = false;                 // STEELLINK: a beam between two members clicked
    std::optional<SteelData> linkFirst_;   // the first of them
    Vec3 linkAt_;                          // where it was clicked  // MOVE: the selection, by two points
    std::optional<Vec3> moveFrom_;
    // The point a click of the view designates: of the scan, else of a solid.
    std::optional<Vec3> PointUnder(int x, int y);
    EquipmentCommand equipmentCommand_;
    SteelCommand steelCommand_;
    // The grade given to the steel placed from now on (the list of the ribbon).
    std::wstring steelMaterial_ = kSteelMaterials[kDefaultSteelMaterial].name;
    POINT lastCursor_ = {};  // last known position of the mouse in the window
    Renderer renderer_;
    OrbitCamera camera_;
    CameraController controller_;
};
