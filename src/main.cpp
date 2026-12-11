#include <windows.h>
#include <dwmapi.h>
#include <GL/gl.h>
#include <commdlg.h>
#include <psapi.h>
#include <shellapi.h>

#include "elements.h"
#include "physics_calculator.h"
#include "project_file.h"
#include "simulation.h"
#include "ui/particle_trail.h"
#include "updater.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cwchar>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <limits>
#include <memory>
#include <new>
#include <random>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
constexpr wchar_t window_title[] = L"Bonderium — 3D Molecular Space";
constexpr wchar_t window_class_name[] = L"BonderiumWindow";
constexpr wchar_t detached_interface_class_name[] =
    L"BonderiumDetachedInterface";
constexpr wchar_t detached_settings_class_name[] =
    L"BonderiumDetachedSettings";
constexpr wchar_t chart_window_class_name[] = L"BonderiumChartWindow";
constexpr wchar_t element_table_window_class_name[] =
    L"BonderiumElementTable";
constexpr wchar_t calculator_window_class_name[] =
    L"BonderiumCalculatorWindow";

constexpr int toolbar_height = 82;
constexpr int footer_height = 126;
constexpr int status_bar_height = 30;
constexpr int tools_panel_width = 324;
constexpr int workspace_rail_width = 82;
constexpr UINT_PTR camera_timer_id = 1;
constexpr UINT_PTR telemetry_timer_id = 2;
constexpr UINT_PTR simulation_timer_id = 3;
constexpr UINT_PTR button_help_timer_id = 4;
constexpr UINT_PTR button_ripple_timer_id = 5;
constexpr std::uint64_t button_ripple_duration_ms = 360;
constexpr UINT_PTR motion_timer_interval_ms = 16;
constexpr UINT simulation_timer_interval_ms = 8;
constexpr unsigned int maximum_catch_up_steps = 12;
constexpr double minimum_time_flow_factor = 0.25;
constexpr double maximum_time_flow_factor = 4.0;
constexpr std::size_t chart_sample_capacity = 3000;
constexpr std::size_t maximum_chart_particles = 8;
constexpr std::uint64_t chart_sample_step_stride = 10;
constexpr std::size_t maximum_undo_states = 5;

constexpr double camera_default_distance = 28.0;
constexpr double camera_minimum_distance = 3.0;
constexpr double camera_maximum_distance = 240.0;
constexpr double camera_zoom_factor = 1.15;
constexpr double camera_move_speed = 12.0;
constexpr double camera_ease_seconds = 0.12;
constexpr double camera_stop_threshold = 0.015;
constexpr double molecule_radius = 0.68;
constexpr double spring_drag_stiffness = 30.0;
constexpr double directional_force_scale = 18.0;
constexpr double maximum_interaction_force = 200.0;
constexpr double field_of_view = 45.0;
constexpr double pi = 3.14159265358979323846;
constexpr std::size_t maximum_visible_force_vectors = 32;
constexpr int low_detail_sphere_index = 3;
constexpr int low_detail_sphere_latitude_steps = 6;
constexpr int low_detail_sphere_longitude_steps = 8;
constexpr int sphere_latitude_steps[]{
    8, 12, 20, low_detail_sphere_latitude_steps};
constexpr int sphere_longitude_steps[]{
    12, 18, 30, low_detail_sphere_longitude_steps};
constexpr double point_render_radius_pixels = 1.25;
constexpr double low_detail_radius_pixels = 6.0;

COLORREF canvas_color = RGB(10, 14, 22);
COLORREF toolbar_color = RGB(15, 20, 30);
COLORREF footer_color = RGB(13, 18, 27);
COLORREF border_color = RGB(37, 49, 66);
COLORREF primary_text_color = RGB(228, 236, 247);
COLORREF muted_text_color = RGB(128, 144, 164);
COLORREF x_axis_color = RGB(69, 214, 201);
COLORREF y_axis_color = RGB(160, 132, 255);
COLORREF z_axis_color = RGB(255, 174, 94);
COLORREF surface_color = RGB(20, 27, 39);
COLORREF active_surface_color = RGB(26, 55, 61);

enum class VisualStyle
{
    deep_space,
    arctic,
    forest,
    amber,
    orchid
};

enum class WorkspacePage
{
    closed,
    objects,
    thermodynamics,
    dynamics,
    model_info,
    settings,
    experiments,
    calculator
};

struct VisualPalette
{
    COLORREF canvas;
    COLORREF toolbar;
    COLORREF panel;
    COLORREF border;
    COLORREF text;
    COLORREF muted;
    COLORREF accent;
    COLORREF secondary;
    COLORREF tertiary;
    COLORREF surface;
    COLORREF active_surface;
};

constexpr VisualPalette visual_palettes[]{
    {RGB(3, 3, 4), RGB(7, 7, 8), RGB(6, 6, 7),
        RGB(38, 23, 12), RGB(240, 235, 227), RGB(145, 128, 111),
        RGB(255, 104, 0), RGB(160, 132, 255), RGB(255, 174, 94),
        RGB(12, 10, 8), RGB(43, 23, 8)},
    {RGB(12, 21, 31), RGB(19, 32, 45), RGB(16, 28, 40),
        RGB(45, 70, 88), RGB(229, 242, 250), RGB(135, 165, 184),
        RGB(92, 207, 240), RGB(120, 171, 235), RGB(113, 220, 199),
        RGB(24, 42, 57), RGB(31, 72, 91)},
    {RGB(12, 22, 20), RGB(19, 34, 30), RGB(16, 29, 26),
        RGB(43, 72, 59), RGB(230, 242, 232), RGB(142, 171, 151),
        RGB(104, 214, 156), RGB(152, 205, 132), RGB(228, 190, 104),
        RGB(23, 43, 35), RGB(31, 72, 53)},
    {RGB(25, 17, 13), RGB(38, 27, 20), RGB(31, 23, 18),
        RGB(83, 60, 42), RGB(250, 239, 222), RGB(184, 155, 126),
        RGB(255, 177, 91), RGB(237, 129, 83), RGB(244, 211, 126),
        RGB(49, 34, 24), RGB(87, 52, 29)},
    {RGB(20, 15, 29), RGB(31, 23, 44), RGB(26, 20, 38),
        RGB(67, 52, 91), RGB(240, 232, 250), RGB(166, 148, 191),
        RGB(202, 132, 255), RGB(132, 162, 255), RGB(255, 142, 203),
        RGB(38, 28, 55), RGB(69, 42, 91)}
};

enum class GraphicsQuality
{
    performance,
    balanced,
    quality
};

enum GraphicsMenuCommand : UINT
{
    menu_toggle_fullscreen = 1,
    menu_quality_performance,
    menu_quality_balanced,
    menu_quality_high,
    menu_toggle_grid,
    menu_toggle_fps_overlay,
    menu_ram_unlimited = 20,
    menu_ram_256_mb,
    menu_ram_512_mb,
    menu_ram_1_gb,
    menu_ram_2_gb,
    menu_ram_4_gb,
    menu_ram_8_gb,
    menu_ram_custom,
    menu_panel_toolbar = 40,
    menu_panel_footer,
    menu_panel_tools,
    menu_separate_interface = 60,
    menu_open_detached_settings,
    menu_open_charts,
    menu_save_project = 80,
    menu_open_project
};

enum class InteractionTool
{
    select,
    spring_drag,
    directional_force
};

enum class MolecularTool
{
    select,
    multi_select,
    square_lattice,
    lasso_select
};

enum class ScenarioAction
{
    apply_force,
    spawn_lattice
};

struct ScenarioStep
{
    ScenarioAction action = ScenarioAction::apply_force;
    double duration_seconds = 1.0;
    simulation::Vec3 force;
    std::vector<std::size_t> targets;
    std::size_t lattice_count = 0;
    simulation::Vec3 lattice_start;
    simulation::Vec3 lattice_end;
};

struct InputDialogState
{
    HWND edits[4]{};
    const wchar_t* title = nullptr;
    const wchar_t* labels[4]{};
    wchar_t values[4][32]{};
    std::size_t field_count = 0;
    bool done = false;
    bool accepted = false;
};

enum InteractionMenuCommand : UINT
{
    menu_interaction_select = 101,
    menu_interaction_spring_drag,
    menu_interaction_directional_force
};

enum ScenarioMenuCommand : UINT
{
    menu_scenario_force_step = 201,
    menu_scenario_lattice_step
};

enum ObjectMenuCommand : UINT
{
    menu_delete_selected_particles = 301,
    menu_delete_all_particles,
    menu_delete_all_walls,
    menu_clear_world
};

using simulation::Vec3;

struct CameraState
{
    Vec3 target{};
    Vec3 velocity{};
    double yaw = -pi / 4.0;
    double pitch = pi / 3.0;
    double distance = camera_default_distance;
    ULONGLONG last_motion_tick = 0;
};

struct Telemetry
{
    ULONGLONG started_at = 0;
    ULONGLONG frame_sample_started_at = 0;
    unsigned int frames_since_sample = 0;
    double frames_per_second = 0.0;
    double frame_time_ms = 0.0;
    double simulation_step_time_ms = 0.0;
    double simulation_steps_per_second = 0.0;
    bool has_frame_sample = false;
    std::uint64_t last_simulation_step_sample = 0;
    ULONGLONG simulation_sample_started_at = 0;
};

struct SimulationWorkerContext
{
    std::unique_ptr<simulation::Engine> engine;
    std::uint64_t source_revision = 0;
    std::uint64_t source_transient_force_revision = 0;
    simulation::Config source_config;
    std::atomic<bool> finished{false};
    bool succeeded = false;
    std::string error;
    double elapsed_ms = 0.0;
};

struct ChartSample
{
    double time = 0.0;
    std::array<double, 5> system_values{};
    std::array<std::array<double, 8>, maximum_chart_particles>
        particle_values{};
};

struct CameraBasis
{
    Vec3 eye;
    Vec3 forward;
    Vec3 right;
    Vec3 up;
};

struct CachedForceArrow
{
    std::array<Vec3, 6> vertices{};
    bool visible = false;
};

CameraState camera_state;
Telemetry telemetry;
LARGE_INTEGER performance_frequency{};
simulation::Engine simulation_engine;
HANDLE simulation_worker_handle = nullptr;
SimulationWorkerContext* simulation_worker_context = nullptr;
bool simulation_worker_discard_result = false;
HDC window_device_context = nullptr;
HGLRC open_gl_context = nullptr;
GLuint sphere_display_lists[4]{};
std::string graphics_renderer;
HFONT title_font = nullptr;
HFONT small_font = nullptr;
HFONT button_font = nullptr;
HFONT status_font = nullptr;
GraphicsQuality graphics_quality = GraphicsQuality::balanced;
std::uint64_t ram_budget_bytes = 0;
std::uint64_t process_private_bytes = 0;
bool process_memory_available = false;
bool grid_visible = true;
bool fps_overlay_visible = false;
bool toolbar_visible = true;
bool footer_visible = true;
bool tools_panel_visible = true;
VisualStyle visual_style = VisualStyle::deep_space;
WorkspacePage workspace_page = WorkspacePage::objects;
bool fullscreen = false;
bool separate_interface_windows = false;
bool english_language = false;
double time_flow_factor = 1.0;
std::filesystem::path user_settings_file;
bool time_slider_dragging = false;
WINDOWPLACEMENT windowed_placement{};
LONG_PTR windowed_style = 0;
LONG_PTR windowed_extended_style = 0;
HWND main_window = nullptr;
HWND detached_interface_window = nullptr;
HWND detached_settings_window = nullptr;
HBRUSH detached_settings_background = nullptr;
HWND chart_window = nullptr;
HWND element_table_window = nullptr;
HWND element_search_edit = nullptr;
HBRUSH element_search_background = nullptr;
std::vector<std::size_t> chart_particle_indices;
std::vector<ChartSample> chart_samples;
std::size_t chart_next_sample = 0;
std::size_t chart_sample_count = 0;
bool chart_recording = false;
std::uint64_t chart_last_recorded_step = 0;
std::size_t chart_quantity = 0;
bool chart_difference_mode = false;
bool chart_selection_initialized = false;
bool molecule_tool_active = false;
bool bond_tool_active = false;
bool wall_tool_active = false;
bool wall_dragging = false;
bool saved_3d_camera = false;
double saved_3d_yaw = -pi / 4.0;
double saved_3d_pitch = pi / 3.0;
Vec3 wall_start{};
Vec3 wall_end{};
MolecularTool molecular_tool = MolecularTool::select;
std::vector<std::size_t> selected_particles;
std::vector<simulation::Engine> undo_history;
std::vector<ScenarioStep> scenario_steps;
bool scenario_running = false;
double scenario_elapsed_seconds = 0.0;
std::size_t active_scenario_step = static_cast<std::size_t>(-1);
std::size_t square_lattice_count = 25;
int selected_element_number = 6;
int highlighted_element_number = 6;
bool square_lattice_dragging = false;
bool square_lattice_for_scenario = false;
bool lasso_dragging = false;
std::vector<POINT> lasso_points;
double pending_lattice_duration = 1.0;
Vec3 square_lattice_start{};
Vec3 square_lattice_end{};
std::uint64_t pending_bond_molecule_id = 0;
bool simulation_running = false;
double simulation_time_accumulator = 0.0;
ULONGLONG last_simulation_tick = 0;

double molecule_placement_height = molecule_radius;
bool pointer_over_scene = false;
bool orbit_dragging = false;
bool pan_dragging = false;
bool button_help_visible = false;
HWND button_help_window = nullptr;
RECT button_help_anchor{};
std::wstring button_help_text;
HWND button_help_candidate_window = nullptr;
RECT button_help_candidate_anchor{};
std::wstring button_help_candidate_text;
bool molecule_dragging = false;
InteractionTool interaction_tool = InteractionTool::spring_drag;
std::size_t interacting_particle = static_cast<std::size_t>(-1);
std::uint64_t selected_molecule_id = 0;
Vec3 molecule_drag_offset{};
CachedForceArrow cached_force_arrow;
std::vector<std::size_t> transient_force_indices_since_snapshot;
POINT pointer_position{};
POINT workspace_pointer_position{};
POINT drag_last_position{};
POINT force_drag_start_position{};

struct ButtonRippleState
{
    HWND window = nullptr;
    RECT area{};
    POINT origin{};
    std::uint64_t started_at = 0;
    bool active = false;
};

ButtonRippleState button_ripple;
ui::ParticleTrailSystem particle_trails;

const wchar_t* localized_text(
    const wchar_t* russian, const wchar_t* english)
{
    return english_language ? english : russian;
}

const wchar_t* translate_ui_text(const wchar_t* text)
{
    if (!english_language || text == nullptr)
    {
        return text;
    }
    struct Translation
    {
        std::wstring_view russian;
        std::wstring_view english;
    };
    static constexpr Translation translations[]{
        {L"ИНСТРУМЕНТЫ", L"TOOLS"},
        {L"Молекулы и инструменты", L"Molecules and tools"},
        {L"Состояние системы", L"System state"},
        {L"Параметры симуляции", L"Simulation settings"},
        {L"Точность и ограничения", L"Accuracy and limits"},
        {L"Оформление и окно", L"Appearance and window"},
        {L"Инструменты опытов", L"Experiment tools"},
        {L"Высшая математика и физика", L"Math and physics"},
        {L"НАСТРОЙКИ", L"SETTINGS"},
        {L"ОБЪЕКТЫ", L"OBJECTS"},
        {L"ТЕРМОДИНАМИКА", L"THERMODYNAMICS"},
        {L"ДИНАМИКА", L"DYNAMICS"},
        {L"ЛАБОРАТОРИЯ", L"LAB"},
        {L"КАЛЬКУЛЯТОР", L"CALCULATOR"},
        {L"О МОДЕЛИ", L"ABOUT"},
        {L"Объекты", L"Objects"},
        {L"Термодинамика", L"Thermodynamics"},
        {L"Динамика", L"Dynamics"},
        {L"Настройки", L"Settings"},
        {L"Лаборатория", L"Lab"},
        {L"Калькулятор", L"Calculator"},
        {L"МОЛЕКУЛЫ", L"PARTICLES"},
        {L"ТЕМПЕРАТУРА", L"TEMPERATURE"},
        {L"КИНЕТИЧЕСКАЯ ЭНЕРГИЯ", L"KINETIC ENERGY"},
        {L"ПОТЕНЦИАЛЬНАЯ ЭНЕРГИЯ", L"POTENTIAL ENERGY"},
        {L"ПОЛНАЯ ЭНЕРГИЯ", L"TOTAL ENERGY"},
        {L"Формула или операция", L"Formula or operation"},
        {L"Выражение или функция f(x)", L"Expression or function f(x)"},
        {L"Параметры", L"Parameters"},
        {L"История вычислений · двойной щелчок вставляет строку в заметку",
            L"Calculation history · double-click inserts a line into notes"},
        {L"ДАВЛЕНИЕ", L"PRESSURE"},
        {L"ПЛОТНОСТЬ", L"DENSITY"},
        {L"КЛАССИЧЕСКАЯ МОДЕЛЬ", L"CLASSICAL MODEL"},
        {L"КАЧЕСТВО ГРАФИКИ", L"GRAPHICS QUALITY"},
        {L"СЕТКА", L"GRID"},
        {L"ОКНО ГРАФИКОВ", L"CHART WINDOW"},
        {L"ДОП. НАСТРОЙКИ", L"MORE SETTINGS"},
        {L"АВТОНАСТРОЙКА ПК", L"AUTO CONFIGURE PC"},
        {L"ПЕРЕЗАПУСК", L"RESTART"},
        {L"ЯЗЫК: РУССКИЙ", L"LANGUAGE: ENGLISH"},
        {L"ТАБЛИЦА ЭЛЕМЕНТОВ", L"PERIODIC TABLE"},
        {L"НАЗНАЧИТЬ ЭЛЕМЕНТ ГРУППЕ", L"SET ELEMENT FOR GROUP"},
        {L"ПАРАМЕТРЫ ГРУППЫ", L"GROUP PARAMETERS"},
        {L"ТЕПЛОВОЙ ИМПУЛЬС", L"THERMAL VELOCITIES"},
        {L"СБРОСИТЬ СКОРОСТИ", L"RESET VELOCITIES"},
        {L"СМЕНИТЬ ЗНАК ЗАРЯДА", L"INVERT CHARGES"},
        {L"ОБРАЗЕЦ ГАЗА · 64", L"GAS SAMPLE · 64"},
        {L"ИОННАЯ ПАРА", L"ION PAIR"},
        {L"РАЗМЕРНОСТЬ: 2D → 3D", L"DIMENSIONS: 2D → 3D"},
        {L"РАЗМЕРНОСТЬ: 3D → 2D", L"DIMENSIONS: 3D → 2D"},
        {L"УДАЛЕНИЕ ОБЪЕКТОВ…", L"DELETE OBJECTS…"},
        {L"ДОБАВИТЬ ПОСТОЯННУЮ СИЛУ", L"ADD CONSTANT FORCE"},
        {L"СНЯТЬ ПОСТОЯННУЮ СИЛУ", L"CLEAR CONSTANT FORCE"},
        {L"СЦЕНА ПУСТА — СОЗДАЙТЕ ПЕРВЫЙ АТОМ.",
            L"THE SCENE IS EMPTY — CREATE YOUR FIRST ATOM."},
        {L"ОТКРЫТЬ ОБЪЕКТЫ", L"OPEN OBJECTS"},
        {L"ПОДСКАЗКА", L"TIP"},
        {L"Выберите элемент и создайте первый атом.",
            L"Choose an element and create your first atom."},
        {L"Выберите свободное место.", L"Choose an empty space."},
        {L"Открывает инструменты создания, выбора и изменения молекул.",
            L"Opens tools to create, select, and edit molecules."},
        {L"Показывает температуру, давление и другие параметры системы.",
            L"Shows temperature, pressure, and other system properties."},
        {L"Позволяет настраивать интегратор, термостат, границы и силы.",
            L"Configure the integrator, thermostat, boundaries, and forces."},
        {L"Показывает сведения о модели и её физических ограничениях.",
            L"Shows model details and its physical limitations."},
        {L"Меняет стиль интерфейса и графические настройки.",
            L"Change the interface theme and graphics settings."},
        {L"Открывает таблицу элементов и инструменты для опытов.",
            L"Opens the periodic table and experiment tools."},
        {L"Открывает физический и математический калькулятор.",
            L"Opens the physics and math calculator."},
        {L"Включает режим размещения нового атома в сцене.",
            L"Enables placement of a new atom in the scene."},
        {L"Запускает или останавливает движение молекул.",
            L"Starts or pauses molecular motion."},
        {L"Открывает меню качества графики, отображения и проекта.",
            L"Opens graphics, display, and project options."},
        {L"Выбирает способ воздействия на молекулу во время симуляции.",
            L"Choose how to interact with particles during simulation."},
        {L"Подбирает графические настройки под характеристики компьютера.",
            L"Choose graphics settings for this computer."},
        {L"Перезапускает приложение; несохранённое состояние будет потеряно.",
            L"Restarts the app; unsaved state will be lost."},
        {L"Скорость симуляционного времени: перетащите ползунок, "
            L"чтобы замедлить или ускорить ход эксперимента.",
            L"Simulation speed: drag the slider to slow down or speed up "
                L"the experiment."},
        {L"Верхняя панель: управление симуляцией, временем, "
            L"настройками и количеством частиц.",
            L"Top bar: simulation, time, settings, and particle count."},
        {L"Закрывает открытую панель инструментов.",
            L"Closes the current tools panel."},
        {L"Применяет стиль «Глубокий космос» к сцене и интерфейсу.",
            L"Applies the Deep Space theme to the scene and interface."},
        {L"Применяет светлую холодную палитру «Арктика».",
            L"Applies the cool, light Arctic theme."},
        {L"Применяет зелёную палитру «Лес».",
            L"Applies the green Forest theme."},
        {L"Применяет тёплую палитру «Янтарь».",
            L"Applies the warm Amber theme."},
        {L"Применяет фиолетовую палитру «Орхидея».",
            L"Applies the purple Orchid theme."},
        {L"Переключает уровень детализации от быстрого к качественному.",
            L"Cycles graphics quality from fast to high quality."},
        {L"Показывает или скрывает координатную сетку сцены.",
            L"Shows or hides the scene grid."},
        {L"Открывает графики параметров симуляции.",
            L"Opens simulation charts."},
        {L"Открывает дополнительные настройки отображения и проекта.",
            L"Opens additional display and project settings."},
        {L"Автоматически подбирает настройки под этот компьютер.",
            L"Automatically selects settings for this computer."},
        {L"Закрывает и заново запускает приложение.",
            L"Closes and restarts the application."},
        {L"Переключает язык всего интерфейса между русским и английским.",
            L"Switches the interface between Russian and English."},
        {L"Повторно показывает краткую инструкцию для новых пользователей.",
            L"Shows the quick-start guide again."},
        {L"Включает размещение атомов выбранного элемента щелчком по сцене.",
            L"Place atoms of the selected element by clicking the scene."},
        {L"Создаёт связь: выберите две молекулы по очереди.",
            L"Create a bond by selecting two particles in turn."},
        {L"Выбирает режим выбора, перетаскивания или приложения силы.",
            L"Choose selection, dragging, or force interaction."},
        {L"Фиксирует выбранные молекулы на месте или снова разрешает движение.",
            L"Freezes selected particles or lets them move again."},
        {L"Включает выбор нескольких молекул для групповых действий.",
            L"Enables selecting multiple particles for group actions."},
        {L"Включает размещение квадратной решётки выбранного размера.",
            L"Enables placement of a square lattice."},
        {L"Добавляет в сценарий новый шаг воздействия или создания решётки.",
            L"Adds a force or lattice step to the scenario."},
        {L"Запускает или останавливает последовательность шагов сценария.",
            L"Runs or stops the scenario steps."},
        {L"Удаляет все шаги из текущего сценария.",
            L"Removes all steps from the current scenario."},
        {L"Включает рисование линии в 2D или плоскости в 3D.",
            L"Enables drawing a line in 2D or a plane in 3D."},
        {L"Переключает симуляцию между двумерным и трёхмерным режимом.",
            L"Switches between 2D and 3D simulation."},
        {L"Открывает таблицу элементов для выбора атома.",
            L"Opens the periodic table to choose an atom."},
        {L"Включает выделение нескольких атомов обводкой мышью.",
            L"Selects multiple atoms by outlining them with the mouse."},
        {L"Открывает действия удаления выбранных или всех объектов.",
            L"Opens options to delete selected or all objects."},
        {L"Задаёт постоянную внешнюю силу выбранным молекулам.",
            L"Applies a constant external force to selected particles."},
        {L"Снимает постоянную внешнюю силу с выбранных молекул.",
            L"Clears the constant external force from selected particles."},
        {L"Переключает выбор молекул, пружинное перетаскивание и силу.",
            L"Cycles selection, spring dragging, and force tools."},
        {L"Выбирает способ регулирования температуры системы.",
            L"Chooses how the system temperature is controlled."},
        {L"Переключает алгоритм интегрирования движения.",
            L"Switches the motion integration algorithm."},
        {L"Выбирает точный или ускоренный расчёт взаимодействия зарядов.",
            L"Chooses exact or accelerated charge interaction calculations."},
        {L"Включает или отключает отражающие границы симуляции.",
            L"Enables or disables reflective simulation boundaries."},
        {L"Включает или отключает гравитацию по оси Z.",
            L"Enables or disables gravity along the Z axis."},
        {L"Открывает запись и просмотр графиков симуляции.",
            L"Opens simulation chart recording and playback."},
        {L"Открывает таблицу для выбора химического элемента.",
            L"Opens the periodic table to choose a chemical element."},
        {L"Назначает выбранный элемент всем выбранным молекулам.",
            L"Assigns the selected element to all selected particles."},
        {L"Изменяет физические параметры выбранной группы частиц.",
            L"Changes physical properties of the selected particles."},
        {L"Научный калькулятор", L"Scientific calculator"},
        {L"Кинетическая энергия  E = mv²/2",
            L"Kinetic energy  E = mv²/2"},
        {L"Импульс  p = mv", L"Momentum  p = mv"},
        {L"Второй закон Ньютона  a = F/m",
            L"Newton's second law  a = F/m"},
        {L"Потенциальная энергия Кулона",
            L"Coulomb potential energy"},
        {L"Сила Кулона", L"Coulomb force"},
        {L"Идеальный газ  p = nRT/V", L"Ideal gas  p = nRT/V"},
        {L"Численная производная f'(x)", L"Numerical derivative f'(x)"},
        {L"Определённый интеграл Симпсона",
            L"Simpson's definite integral"},
        {L"Масса m (кг)", L"Mass m (kg)"},
        {L"Скорость v (м/с)", L"Velocity v (m/s)"},
        {L"Сила F (Н)", L"Force F (N)"},
        {L"Заряд q₁ (Кл)", L"Charge q₁ (C)"},
        {L"Заряд q₂ (Кл)", L"Charge q₂ (C)"},
        {L"Расстояние r (м)", L"Distance r (m)"},
        {L"Количество вещества n (моль)",
            L"Amount of substance n (mol)"},
        {L"Температура T (К)", L"Temperature T (K)"},
        {L"Объём V (м³)", L"Volume V (m³)"},
        {L"Точка x", L"Point x"},
        {L"Шаг h > 0", L"Step h > 0"},
        {L"Нижний предел a", L"Lower bound a"},
        {L"Верхний предел b", L"Upper bound b"},
        {L"Вычислить", L"Calculate"},
        {L"Вставить результат в заметку", L"Insert result into notes"},
        {L"Открыть", L"Open"},
        {L"Сохранить", L"Save"},
        {L"Введите выражение или выберите формулу.",
            L"Enter an expression or select a formula."},
        {L"Новая заметка", L"New note"},
        {L"Задаёт выбранным молекулам случайные тепловые скорости.",
            L"Assigns random thermal velocities to selected particles."},
        {L"Обнуляет скорости выбранных молекул.",
            L"Resets selected particle velocities to zero."},
        {L"Меняет знак заряда выбранных молекул.",
            L"Inverts the charge of selected particles."},
        {L"Создаёт демонстрационный образец газа.",
            L"Creates a demonstration gas sample."},
        {L"Создаёт пару ионов с противоположными зарядами.",
            L"Creates an ion pair with opposite charges."},
        {L"Создаёт учебную модель молекулы воды H₂O с двумя связями.",
            L"Creates a simple water molecule model with two bonds."},
        {L"Создаёт чередующуюся ионную решётку NaCl.",
            L"Creates an alternating NaCl ionic lattice."},
        {L"Отменяет последнее создание, удаление или перемещение частиц.",
            L"Undoes the last particle creation, deletion, or move."},
        {L"Панель объектов: инструменты размещения, выбора и "
            L"редактирования молекул.",
            L"Objects panel: tools to place, select, and edit particles."},
        {L"Показатели термодинамики и энергии текущей системы.",
            L"Thermodynamic and energy measurements for the current system."},
        {L"Параметры, определяющие интегрирование и динамику системы.",
            L"Settings that control system dynamics and integration."},
        {L"Описание модели и физических ограничений симуляции.",
            L"Model description and simulation limitations."},
        {L"Настройки внешнего вида, окна и качества отображения.",
            L"Appearance, window, and display quality settings."},
        {L"Лабораторные инструменты и операции над группами частиц.",
            L"Lab tools and operations on particle groups."},
        {L"Боковая панель разделов: объекты, динамика, термодинамика, "
            L"настройки, лаборатория и информация о модели.",
            L"Navigation: objects, dynamics, thermodynamics, settings, lab, "
                L"and model information."},
        {L"Строка состояния: физические показатели, FPS, время "
            L"кадра и информация о графическом адаптере.",
            L"Status bar: physical metrics, FPS, frame time, and graphics "
                L"adapter information."},
        {L"Индикатор FPS показывает частоту отрисовки кадров сцены.",
            L"The FPS indicator shows the scene rendering rate."},
        {L"Рабочая область симуляции: здесь отображаются молекулы. "
            L"Колесо меняет масштаб, правая кнопка вращает камеру, "
            L"средняя кнопка перемещает вид.",
            L"Simulation workspace: molecules appear here. Use the wheel to "
                L"zoom, right-drag to rotate, and middle-drag to pan."}
    };
    const std::wstring_view source(text);
    for (const Translation& translation : translations)
    {
        if (source == translation.russian)
        {
            return translation.english.data();
        }
    }
    return text;
}

bool read_setting_text(const wchar_t* section, const wchar_t* name,
    std::wstring& value)
{
    if (user_settings_file.empty())
    {
        return false;
    }

    wchar_t buffer[128]{};
    const DWORD length = GetPrivateProfileStringW(section, name, L"",
        buffer, static_cast<DWORD>(std::size(buffer)),
        user_settings_file.c_str());
    if (length == 0 || length >= std::size(buffer))
    {
        return false;
    }
    value.assign(buffer, length);
    return true;
}

bool read_setting_integer(const wchar_t* section, const wchar_t* name,
    int& value)
{
    std::wstring text;
    if (!read_setting_text(section, name, text))
    {
        return false;
    }

    wchar_t* end = nullptr;
    const long parsed = std::wcstol(text.c_str(), &end, 10);
    if (end == text.c_str() || *end != L'\0' ||
        parsed < (std::numeric_limits<int>::min)() ||
        parsed > (std::numeric_limits<int>::max)())
    {
        return false;
    }
    value = static_cast<int>(parsed);
    return true;
}

bool read_setting_unsigned(const wchar_t* section, const wchar_t* name,
    std::uint64_t& value)
{
    std::wstring text;
    if (!read_setting_text(section, name, text))
    {
        return false;
    }

    wchar_t* end = nullptr;
    if (text.front() == L'-')
    {
        return false;
    }
    const unsigned long long parsed = std::wcstoull(text.c_str(), &end, 10);
    if (end == text.c_str() || *end != L'\0')
    {
        return false;
    }
    value = static_cast<std::uint64_t>(parsed);
    return true;
}

bool read_setting_double(const wchar_t* section, const wchar_t* name,
    double& value)
{
    std::wstring text;
    if (!read_setting_text(section, name, text))
    {
        return false;
    }

    wchar_t* end = nullptr;
    const double parsed = std::wcstod(text.c_str(), &end);
    if (end == text.c_str() || *end != L'\0' || !std::isfinite(parsed))
    {
        return false;
    }
    value = parsed;
    return true;
}

bool read_setting_bool(const wchar_t* section, const wchar_t* name,
    bool& value)
{
    int parsed = 0;
    if (!read_setting_integer(section, name, parsed) ||
        (parsed != 0 && parsed != 1))
    {
        return false;
    }
    value = parsed != 0;
    return true;
}

void load_legacy_language_preference()
{
    HKEY key = nullptr;
    const LSTATUS open_status = RegOpenKeyExW(HKEY_CURRENT_USER,
        L"Software\\Bonderium", 0, KEY_QUERY_VALUE, &key);
    if (open_status != ERROR_SUCCESS)
    {
        return;
    }

    DWORD value = 0;
    DWORD value_size = sizeof(value);
    DWORD value_type = 0;
    if (RegQueryValueExW(key, L"Language", nullptr, &value_type,
            reinterpret_cast<BYTE*>(&value), &value_size) == ERROR_SUCCESS &&
        value_type == REG_DWORD && value_size == sizeof(value))
    {
        english_language = value != 0;
    }
    RegCloseKey(key);
}

bool save_user_settings(HWND owner)
{
    if (user_settings_file.empty())
    {
        MessageBoxW(owner,
            L"Не удалось определить папку для файла настроек.",
            L"Bonderium", MB_OK | MB_ICONERROR);
        return false;
    }

    std::error_code file_error;
    std::filesystem::create_directories(
        user_settings_file.parent_path(), file_error);
    if (file_error)
    {
        MessageBoxW(owner,
            L"Не удалось создать папку для файла настроек.",
            L"Bonderium", MB_OK | MB_ICONERROR);
        return false;
    }

    const std::filesystem::path temporary_file =
        user_settings_file.wstring() + L".tmp";
    std::ofstream output(temporary_file, std::ios::out | std::ios::trunc);
    if (!output)
    {
        MessageBoxW(owner, L"Не удалось записать файл настроек.",
            L"Bonderium", MB_OK | MB_ICONERROR);
        return false;
    }

    const simulation::Config& config = simulation_engine.config();
    const WorkspacePage saved_page =
        workspace_page >= WorkspacePage::objects &&
            workspace_page <= WorkspacePage::experiments
        ? workspace_page : WorkspacePage::objects;
    output << std::setprecision(17)
        << "[Appearance]\n"
        << "VisualStyle=" << static_cast<int>(visual_style) << '\n'
        << "English=" << (english_language ? 1 : 0) << '\n'
        << "GraphicsQuality=" << static_cast<int>(graphics_quality) << '\n'
        << "GridVisible=" << (grid_visible ? 1 : 0) << '\n'
        << "FpsOverlay=" << (fps_overlay_visible ? 1 : 0) << '\n'
        << "ToolbarVisible=" << (toolbar_visible ? 1 : 0) << '\n'
        << "FooterVisible=" << (footer_visible ? 1 : 0) << '\n'
        << "ToolsPanelVisible=" << (tools_panel_visible ? 1 : 0) << '\n'
        << "TimeFlowFactor=" << time_flow_factor << '\n'
        << "RamBudgetBytes=" << ram_budget_bytes << '\n'
        << "WorkspacePage=" << static_cast<int>(saved_page) << '\n'
        << "\n[Simulation]\n"
        << "TimeStep=" << config.time_step << '\n'
        << "Cutoff=" << config.cutoff << '\n'
        << "NeighborSkin=" << config.neighbor_skin << '\n'
        << "TargetTemperature=" << config.target_temperature << '\n'
        << "ThermostatRate=" << config.thermostat_rate << '\n'
        << "GravityZ=" << config.gravity_z << '\n'
        << "CoulombConstant=" << config.coulomb_constant << '\n'
        << "BarnesHutTheta=" << config.barnes_hut_theta << '\n'
        << "WallStiffness=" << config.wall_stiffness << '\n'
        << "BoundaryMin=" << config.boundary_min << '\n'
        << "BoundaryMax=" << config.boundary_max << '\n'
        << "Restitution=" << config.restitution << '\n'
        << "MaximumSpeed=" << config.maximum_speed << '\n'
        << "TwoDimensional=" << (config.two_dimensional ? 1 : 0) << '\n'
        << "Integrator=" << static_cast<int>(config.integrator) << '\n'
        << "Thermostat=" << static_cast<int>(config.thermostat) << '\n'
        << "BoundaryMode=" << static_cast<int>(config.boundary_mode) << '\n'
        << "CoulombSolver=" << static_cast<int>(config.coulomb_solver) << '\n';
    output.flush();
    if (!output)
    {
        output.close();
        DeleteFileW(temporary_file.c_str());
        MessageBoxW(owner, L"Не удалось полностью записать настройки.",
            L"Bonderium", MB_OK | MB_ICONERROR);
        return false;
    }
    output.close();

    if (!MoveFileExW(temporary_file.c_str(), user_settings_file.c_str(),
            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
    {
        DeleteFileW(temporary_file.c_str());
        MessageBoxW(owner, L"Не удалось сохранить файл настроек.",
            L"Bonderium", MB_OK | MB_ICONERROR);
        return false;
    }
    return true;
}

void load_user_preferences()
{
    wchar_t app_data[MAX_PATH]{};
    const DWORD app_data_length = GetEnvironmentVariableW(
        L"APPDATA", app_data, static_cast<DWORD>(std::size(app_data)));
    if (app_data_length == 0 || app_data_length >= std::size(app_data))
    {
        MessageBoxW(nullptr,
            L"Не удалось определить папку пользовательских настроек.",
            L"Bonderium", MB_OK | MB_ICONERROR);
        return;
    }
    user_settings_file =
        std::filesystem::path(app_data) / L"Bonderium" / L"settings.ini";

    if (GetFileAttributesW(user_settings_file.c_str()) ==
        INVALID_FILE_ATTRIBUTES)
    {
        load_legacy_language_preference();
        return;
    }

    int value = 0;
    if (read_setting_integer(L"Appearance", L"VisualStyle", value) &&
        value >= 0 && value < static_cast<int>(std::size(visual_palettes)))
    {
        visual_style = static_cast<VisualStyle>(value);
    }
    read_setting_bool(L"Appearance", L"English", english_language);
    if (read_setting_integer(L"Appearance", L"GraphicsQuality", value) &&
        value >= static_cast<int>(GraphicsQuality::performance) &&
        value <= static_cast<int>(GraphicsQuality::quality))
    {
        graphics_quality = static_cast<GraphicsQuality>(value);
    }
    read_setting_bool(L"Appearance", L"GridVisible", grid_visible);
    read_setting_bool(L"Appearance", L"FpsOverlay", fps_overlay_visible);
    read_setting_bool(L"Appearance", L"ToolbarVisible", toolbar_visible);
    read_setting_bool(L"Appearance", L"FooterVisible", footer_visible);
    read_setting_bool(L"Appearance", L"ToolsPanelVisible",
        tools_panel_visible);
    double double_value = 0.0;
    if (read_setting_double(L"Appearance", L"TimeFlowFactor", double_value) &&
        double_value >= minimum_time_flow_factor &&
        double_value <= maximum_time_flow_factor)
    {
        time_flow_factor = double_value;
    }
    std::uint64_t unsigned_value = 0;
    if (read_setting_unsigned(L"Appearance", L"RamBudgetBytes",
            unsigned_value) &&
        unsigned_value <= 64ULL * 1024 * 1024 * 1024)
    {
        ram_budget_bytes = unsigned_value;
    }
    if (read_setting_integer(L"Appearance", L"WorkspacePage", value) &&
        value >= static_cast<int>(WorkspacePage::objects) &&
        value <= static_cast<int>(WorkspacePage::experiments))
    {
        workspace_page = static_cast<WorkspacePage>(value);
    }

    const simulation::Config defaults = simulation_engine.config();
    simulation::Config& config = simulation_engine.config();
    read_setting_double(L"Simulation", L"TimeStep", config.time_step);
    read_setting_double(L"Simulation", L"Cutoff", config.cutoff);
    read_setting_double(L"Simulation", L"NeighborSkin", config.neighbor_skin);
    read_setting_double(L"Simulation", L"TargetTemperature",
        config.target_temperature);
    read_setting_double(L"Simulation", L"ThermostatRate",
        config.thermostat_rate);
    read_setting_double(L"Simulation", L"GravityZ", config.gravity_z);
    read_setting_double(L"Simulation", L"CoulombConstant",
        config.coulomb_constant);
    read_setting_double(L"Simulation", L"BarnesHutTheta",
        config.barnes_hut_theta);
    read_setting_double(L"Simulation", L"WallStiffness",
        config.wall_stiffness);
    read_setting_double(L"Simulation", L"BoundaryMin",
        config.boundary_min);
    read_setting_double(L"Simulation", L"BoundaryMax",
        config.boundary_max);
    read_setting_double(L"Simulation", L"Restitution", config.restitution);
    read_setting_double(L"Simulation", L"MaximumSpeed",
        config.maximum_speed);
    read_setting_bool(L"Simulation", L"TwoDimensional",
        config.two_dimensional);
    if (read_setting_integer(L"Simulation", L"Integrator", value) &&
        value >= static_cast<int>(simulation::Integrator::velocity_verlet) &&
        value <= static_cast<int>(simulation::Integrator::kick_drift_kick))
    {
        config.integrator = static_cast<simulation::Integrator>(value);
    }
    if (read_setting_integer(L"Simulation", L"Thermostat", value) &&
        value >= static_cast<int>(simulation::Thermostat::none) &&
        value <= static_cast<int>(
            simulation::Thermostat::acceleration_damping))
    {
        config.thermostat = static_cast<simulation::Thermostat>(value);
    }
    if (read_setting_integer(L"Simulation", L"BoundaryMode", value) &&
        value >= static_cast<int>(simulation::BoundaryMode::none) &&
        value <= static_cast<int>(simulation::BoundaryMode::periodic))
    {
        config.boundary_mode = static_cast<simulation::BoundaryMode>(value);
    }
    if (read_setting_integer(L"Simulation", L"CoulombSolver", value) &&
        value >= static_cast<int>(simulation::CoulombSolver::direct) &&
        value <= static_cast<int>(simulation::CoulombSolver::barnes_hut))
    {
        config.coulomb_solver = static_cast<simulation::CoulombSolver>(value);
    }

    std::string validation_error;
    if (!simulation_engine.refresh_state(validation_error))
    {
        config = defaults;
        simulation_engine.invalidate_forces();
        MessageBoxW(nullptr,
            L"Файл настроек содержит несовместимые параметры симуляции. "
            L"Загружены значения по умолчанию.",
            L"Bonderium", MB_OK | MB_ICONWARNING);
    }
}
HWND calculator_window = nullptr;
HWND calculator_formula_combo = nullptr;
HWND calculator_expression_edit = nullptr;
HWND calculator_parameter_labels[3]{};
HWND calculator_parameter_edits[3]{};
HWND calculator_result_control = nullptr;
HWND calculator_history_list = nullptr;
HWND calculator_notes_edit = nullptr;
HWND calculator_save_note_button = nullptr;
HWND calculator_open_note_button = nullptr;
HWND calculator_note_path_control = nullptr;
std::wstring calculator_note_path;
bool calculator_note_dirty = false;

Vec3 operator+(Vec3 left, Vec3 right)
{
    return Vec3{left.x + right.x, left.y + right.y, left.z + right.z};
}

Vec3 operator-(Vec3 left, Vec3 right)
{
    return Vec3{left.x - right.x, left.y - right.y, left.z - right.z};
}

Vec3 operator*(Vec3 vector, double scalar)
{
    return Vec3{vector.x * scalar, vector.y * scalar, vector.z * scalar};
}

double dot(Vec3 left, Vec3 right)
{
    return left.x * right.x + left.y * right.y + left.z * right.z;
}

Vec3 cross(Vec3 left, Vec3 right)
{
    return Vec3{
        left.y * right.z - left.z * right.y,
        left.z * right.x - left.x * right.z,
        left.x * right.y - left.y * right.x};
}

Vec3 normalized(Vec3 vector)
{
    const double length = std::sqrt(dot(vector, vector));
    return length > 1e-12 ? vector * (1.0 / length) : Vec3{};
}

COLORREF element_color(int atomic_number)
{
    const elements::Element* element = elements::find(atomic_number);
    if (element == nullptr)
    {
        return primary_text_color;
    }
    const unsigned int color = elements::category_color(element->category);
    return RGB((color >> 16U) & 0xFFU, (color >> 8U) & 0xFFU,
        color & 0xFFU);
}

double element_model_mass(const elements::Element& element)
{
    return element.atomic_mass / 12.011;
}

double element_model_sigma(const elements::Element& element)
{
    return (std::clamp)(element.covalent_radius_pm * 0.016, 0.35, 4.2);
}

double particle_display_radius(double sigma)
{
    return sigma * 0.5612310241546865;
}

double element_display_radius(int atomic_number)
{
    const elements::Element* element = elements::find(atomic_number);
    return element == nullptr ? molecule_radius
                              : particle_display_radius(element_model_sigma(*element));
}

double element_model_epsilon(const elements::Element& element)
{
    switch (element.category)
    {
    case elements::Category::noble_gas: return 0.06;
    case elements::Category::alkali_metal:
    case elements::Category::alkaline_earth_metal:
    case elements::Category::transition_metal:
    case elements::Category::post_transition_metal: return 0.16;
    default: return 0.1;
    }
}

bool set_tracked_transient_force(std::size_t particle_index, Vec3 force)
{
    const std::uint64_t revision_before =
        simulation_engine.transient_force_revision();
    if (!simulation_engine.set_transient_force(particle_index, force))
    {
        return false;
    }
    if (simulation_engine.transient_force_revision() != revision_before)
    {
        transient_force_indices_since_snapshot.push_back(particle_index);
    }
    return true;
}

bool configure_particle_element(std::size_t particle_index,
    int atomic_number, double charge = 0.0, bool fixed = false)
{
    const elements::Element* element = elements::find(atomic_number);
    if (element == nullptr)
    {
        return false;
    }
    return simulation_engine.set_particle_properties(particle_index,
               element_model_mass(*element), charge,
               element_model_sigma(*element),
               element_model_epsilon(*element), fixed) &&
        simulation_engine.set_particle_element(particle_index, atomic_number);
}

int scene_width(const RECT& client_area)
{
    return (std::max)(1, static_cast<int>(
        client_area.right - client_area.left));
}

void apply_visual_style(VisualStyle style)
{
    const std::size_t index = static_cast<std::size_t>(style);
    if (index >= std::size(visual_palettes))
    {
        return;
    }
    visual_style = style;
    const VisualPalette& palette = visual_palettes[index];
    canvas_color = palette.canvas;
    toolbar_color = palette.toolbar;
    footer_color = palette.panel;
    border_color = palette.border;
    primary_text_color = palette.text;
    muted_text_color = palette.muted;
    x_axis_color = palette.accent;
    y_axis_color = palette.secondary;
    z_axis_color = palette.tertiary;
    surface_color = palette.surface;
    active_surface_color = palette.active_surface;
    if (element_table_window != nullptr)
    {
        HBRUSH themed_background = CreateSolidBrush(surface_color);
        if (themed_background == nullptr)
        {
            MessageBoxW(main_window,
                L"Не удалось обновить фон поля поиска элементов.",
                L"Настройки оформления", MB_OK | MB_ICONERROR);
        }
        else
        {
            if (element_search_background != nullptr)
            {
                DeleteObject(element_search_background);
            }
            element_search_background = themed_background;
        }
        InvalidateRect(element_table_window, nullptr, FALSE);
    }
    if (chart_window != nullptr)
    {
        InvalidateRect(chart_window, nullptr, FALSE);
    }
}

RECT scene_area(const RECT& client_area)
{
    const int top = client_area.top +
        (!separate_interface_windows && toolbar_visible ? toolbar_height : 0);
    const int bottom = (std::max)(top,
        static_cast<int>(client_area.bottom) -
            (separate_interface_windows ? 0 : status_bar_height +
                (footer_visible ? footer_height : 0)));
    if (separate_interface_windows)
    {
        return RECT{client_area.left, top, client_area.right, bottom};
    }
    const int left = (std::min)(client_area.right,
        client_area.left + workspace_rail_width);
    const int right = (std::max)(left,
        static_cast<int>(client_area.right) -
            (tools_panel_visible ? tools_panel_width : 0));
    return RECT{left, top, right, bottom};
}

RECT toolbar_area(const RECT& client_area)
{
    return RECT{client_area.left, client_area.top, client_area.right,
        client_area.top + toolbar_height};
}

RECT footer_area(const RECT& client_area)
{
    const int right = (std::max)(
        client_area.left + workspace_rail_width,
        client_area.right - (tools_panel_visible ? tools_panel_width : 0));
    return RECT{
        client_area.left + workspace_rail_width,
        client_area.bottom - status_bar_height - footer_height,
        right,
        client_area.bottom - status_bar_height};
}

RECT status_bar_area(const RECT& client_area)
{
    return RECT{client_area.left,
        client_area.bottom - status_bar_height,
        client_area.right, client_area.bottom};
}

RECT tools_panel_area(const RECT& client_area)
{
    return RECT{
        client_area.right - tools_panel_width,
        client_area.top + (toolbar_visible ? toolbar_height : 0),
        client_area.right,
        client_area.bottom -
            (separate_interface_windows ? 0 : status_bar_height)};
}

RECT tools_panel_button_area(const RECT& client_area, int row)
{
    const RECT panel = tools_panel_area(client_area);
    if (workspace_page == WorkspacePage::objects)
    {
        const int card_top = panel.top + 52;
        const int half_gap = 8;
        const int half_width = (panel.right - panel.left - 32 - half_gap) / 2;
        const int left = panel.left + 16;
        const int right = left + half_width + half_gap;
        int top = 0;
        int button_height = 32;
        bool half_width_button = false;
        switch (row)
        {
        case 0: top = card_top + 27; break;
        case 1: top = card_top + 65; half_width_button = true; break;
        case 5: top = card_top + 65; half_width_button = true; break;
        case 2: top = card_top + 139; break;
        case 3: top = card_top + 177; half_width_button = true; break;
        case 4: top = card_top + 177; half_width_button = true; break;
        case 12: top = card_top + 215; half_width_button = true; break;
        case 13: top = card_top + 215; half_width_button = true; break;
        case 6: top = card_top + 294; half_width_button = true; break;
        case 7: top = card_top + 294; half_width_button = true; break;
        case 8: top = card_top + 332; break;
        case 9: top = card_top + 412; half_width_button = true; break;
        case 10: top = card_top + 412; half_width_button = true; break;
        case 14: top = card_top + 450; half_width_button = true; break;
        case 15: top = card_top + 450; half_width_button = true; break;
        case 16: top = card_top + 530; break;
        default: return RECT{};
        }
        if (row == 2)
        {
            button_height = 36;
        }
        const bool right_column = row == 5 || row == 4 || row == 13 ||
            row == 7 || row == 10 || row == 15;
        const int button_left = half_width_button && right_column
            ? right : left;
        const int button_right = half_width_button
            ? button_left + half_width : panel.right - 16;
        return RECT{button_left, top, button_right, top + button_height};
    }
    if (workspace_page == WorkspacePage::thermodynamics)
    {
        const int top = panel.top + 408 + row * 38;
        return RECT{panel.left + 12, top, panel.right - 12, top + 32};
    }
    const int row_spacing =
        36;
    const int top = panel.top + 48 + row * row_spacing;
    return RECT{panel.left + 12, top, panel.right - 12, top + 30};
}

bool rectangles_intersect(const RECT& first, const RECT& second)
{
            return first.left < second.right && first.right > second.left &&
                first.top < second.bottom && first.bottom > second.top;
}

RECT molecule_tool_area(const RECT& client_area)
{
    return RECT{
        client_area.left + 252, client_area.top + 20,
        client_area.left + 358, client_area.top + 62};
}

RECT simulation_tool_area(const RECT& client_area)
{
    return RECT{
        client_area.left + 370, client_area.top + 20,
        client_area.left + 474, client_area.top + 62};
}

RECT time_flow_slider_area(const RECT& client_area)
{
    const int left = client_area.left + 496;
    const int right = (std::min)(left + 192,
        (std::max)(left + 88,
            static_cast<int>(client_area.right) - 344));
    return RECT{left, client_area.top + 16,
        right, client_area.top + 64};
}

void set_time_flow_from_pointer(HWND window, POINT position)
{
    RECT client_area{};
    GetClientRect(window, &client_area);
    const RECT slider = time_flow_slider_area(client_area);
    const int left = slider.left + 8;
    const int right = slider.right - 8;
    const double fraction = static_cast<double>(
        (std::clamp)(static_cast<int>(position.x), left, right) - left) /
        static_cast<double>((std::max)(1, right - left));
    time_flow_factor = minimum_time_flow_factor +
        fraction * (maximum_time_flow_factor - minimum_time_flow_factor);
    InvalidateRect(window, &slider, FALSE);
    if (detached_interface_window != nullptr)
    {
        InvalidateRect(detached_interface_window, nullptr, FALSE);
    }
}

RECT graphics_tool_area(const RECT& client_area)
{
    return RECT{client_area.right - 70, client_area.top + 20,
        client_area.right - 16, client_area.top + 62};
}

RECT save_project_tool_area(const RECT& client_area)
{
    const RECT settings = graphics_tool_area(client_area);
    return RECT{settings.left - 130, client_area.top + 20,
        settings.left - 12, client_area.top + 62};
}

RECT workspace_category_area(const RECT& client_area, WorkspacePage page)
{
    int page_index = -1;
    switch (page)
    {
    case WorkspacePage::objects: page_index = 0; break;
    case WorkspacePage::dynamics: page_index = 1; break;
    case WorkspacePage::experiments: page_index = 2; break;
    case WorkspacePage::thermodynamics: page_index = 3; break;
    case WorkspacePage::model_info: page_index = 4; break;
    case WorkspacePage::settings: page_index = 5; break;
    default: return RECT{};
    }
    const int top = client_area.top +
        (toolbar_visible ? toolbar_height : 0) + 10 + page_index * 78;
    return RECT{client_area.left + 8, top,
        client_area.left + workspace_rail_width - 8, top + 66};
}

RECT molecule_tool_area(const RECT& client_area);
RECT simulation_tool_area(const RECT& client_area);
RECT graphics_tool_area(const RECT& client_area);

int hovered_ui_target(const RECT& client_area, POINT position)
{
    const WorkspacePage pages[]{
        WorkspacePage::objects, WorkspacePage::dynamics,
        WorkspacePage::experiments, WorkspacePage::thermodynamics,
        WorkspacePage::model_info, WorkspacePage::settings};
    for (std::size_t index = 0; index < std::size(pages); ++index)
    {
        const RECT button = workspace_category_area(client_area, pages[index]);
        if (PtInRect(&button, position))
        {
            return static_cast<int>(index);
        }
    }
    const RECT buttons[]{
        molecule_tool_area(client_area),
        simulation_tool_area(client_area),
        save_project_tool_area(client_area),
        graphics_tool_area(client_area)};
    for (std::size_t index = 0; index < std::size(buttons); ++index)
    {
        if (PtInRect(&buttons[index], position))
        {
            return 10 + static_cast<int>(index);
        }
    }
    return -1;
}

bool interface_button_help(
    HWND window, const RECT& client_area, POINT position,
    RECT& button, std::wstring& text);

RECT button_help_bounds(const RECT& client_area, const RECT& anchor)
{
    constexpr int width = 250;
    constexpr int height = 82;
    constexpr int margin = 8;
    const int minimum_left = static_cast<int>(client_area.left) + margin;
    const int maximum_left = (std::max)(minimum_left,
        static_cast<int>(client_area.right) - width - margin);
    int left = anchor.left - width - margin;
    if (left < minimum_left)
    {
        left = anchor.right + margin;
    }
    left = (std::clamp)(left, minimum_left, maximum_left);
    const int center_y = (anchor.top + anchor.bottom) / 2;
    const int minimum_top = static_cast<int>(client_area.top) + margin;
    const int maximum_top = (std::max)(minimum_top,
        static_cast<int>(client_area.bottom) - height - margin);
    const int top = (std::clamp)(center_y - height / 2,
        minimum_top, maximum_top);
    return RECT{left, top, left + width, top + height};
}

void invalidate_button_help(HWND window, const RECT& client_area,
    const RECT& anchor)
{
    if (window == nullptr)
    {
        return;
    }
    RECT target_client = client_area;
    GetClientRect(window, &target_client);
    InvalidateRect(window, &anchor, FALSE);
    const RECT help_bounds = button_help_bounds(target_client, anchor);
    InvalidateRect(window, &help_bounds, FALSE);
}

void update_button_hover(HWND window, const RECT& client_area, POINT position)
{
    const bool interface_window =
        (window == main_window && !separate_interface_windows) ||
        (window == detached_interface_window && separate_interface_windows);
    const POINT previous_position = workspace_pointer_position;
    const int old_target = interface_window
        ? hovered_ui_target(client_area, previous_position) : -1;
    if (interface_window)
    {
        workspace_pointer_position = position;
    }
    if (button_help_candidate_window == window)
    {
        KillTimer(window, button_help_timer_id);
        button_help_candidate_window = nullptr;
        button_help_candidate_text.clear();
    }
    if (button_help_visible && button_help_window == window)
    {
        invalidate_button_help(window, client_area, button_help_anchor);
        button_help_visible = false;
        button_help_window = nullptr;
        button_help_text.clear();
    }
    const int new_target = interface_window
        ? hovered_ui_target(client_area, position) : -1;
    const auto invalidate_target = [&](int target) {
        RECT area{};
        if (target >= 0 && target < 6)
        {
            const WorkspacePage pages[]{
                WorkspacePage::objects, WorkspacePage::dynamics,
                WorkspacePage::experiments, WorkspacePage::thermodynamics,
                WorkspacePage::model_info, WorkspacePage::settings};
            area = workspace_category_area(client_area, pages[target]);
        }
        else if (target >= 10 && target < 14)
        {
            const RECT buttons[]{
                molecule_tool_area(client_area),
                simulation_tool_area(client_area),
                save_project_tool_area(client_area),
                graphics_tool_area(client_area)};
            area = buttons[target - 10];
        }
        if (area.right > area.left && area.bottom > area.top)
        {
            InvalidateRect(window, &area, FALSE);
        }
    };
    if (old_target != new_target)
    {
        invalidate_target(old_target);
        invalidate_target(new_target);
    }

    if (interface_window && tools_panel_visible)
    {
        for (int row = 0; row < 17; ++row)
        {
            const RECT area = tools_panel_button_area(client_area, row);
            if ((PtInRect(&area, previous_position) != FALSE) !=
                (PtInRect(&area, position) != FALSE))
            {
                InvalidateRect(window, &area, FALSE);
            }
        }
    }
}

void show_delayed_button_help(HWND window)
{
    if (window == nullptr || button_help_candidate_window != window)
    {
        return;
    }
    KillTimer(window, button_help_timer_id);

    POINT cursor{};
    if (!GetCursorPos(&cursor) || !ScreenToClient(window, &cursor))
    {
        button_help_candidate_window = nullptr;
        button_help_candidate_text.clear();
        return;
    }

    RECT client_area{};
    GetClientRect(window, &client_area);
    RECT anchor{};
    std::wstring text;
    if (!interface_button_help(window, client_area, cursor, anchor, text) ||
        text != button_help_candidate_text)
    {
        button_help_candidate_window = nullptr;
        button_help_candidate_text.clear();
        return;
    }

    button_help_visible = true;
    button_help_window = window;
    button_help_anchor = button_help_candidate_anchor;
    button_help_text = button_help_candidate_text;
    button_help_candidate_window = nullptr;
    button_help_candidate_text.clear();
    invalidate_button_help(window, client_area, button_help_anchor);
}

void dismiss_button_help(HWND window)
{
    if (button_help_candidate_window == window)
    {
        KillTimer(window, button_help_timer_id);
        button_help_candidate_window = nullptr;
        button_help_candidate_text.clear();
    }
    if (!button_help_visible || button_help_window != window)
    {
        return;
    }
    RECT client_area{};
    GetClientRect(window, &client_area);
    invalidate_button_help(window, client_area, button_help_anchor);
    button_help_visible = false;
    button_help_window = nullptr;
    button_help_text.clear();
}

bool interface_button_help(
    HWND window, const RECT& client_area, POINT position,
    RECT& button, std::wstring& text)
{
    const bool interface_window =
        (window == main_window && !separate_interface_windows) ||
        (window == detached_interface_window && separate_interface_windows);
    const bool scene_window = window == main_window;
    if (!interface_window && !scene_window)
    {
        return false;
    }

    const auto set_area_description = [&](const wchar_t* description) {
        button = RECT{position.x - 1, position.y - 1,
            position.x + 2, position.y + 2};
        text = description;
        return true;
    };
    const WorkspacePage pages[]{
        WorkspacePage::objects, WorkspacePage::dynamics,
        WorkspacePage::experiments, WorkspacePage::thermodynamics,
        WorkspacePage::model_info, WorkspacePage::settings};
    const wchar_t* page_descriptions[]{
        L"Открывает сцену и инструменты работы с частицами.",
        L"Настраивает интегратор, термостат, границы и силы.",
        L"Открывает таблицу элементов и подготовленные образцы.",
        L"Показывает метрики, графики и физический калькулятор.",
        L"Сведения о модели и её физических ограничениях.",
        L"Стиль интерфейса и параметры отображения."};
    for (std::size_t index = 0; interface_window &&
         index < std::size(pages); ++index)
    {
        button = workspace_category_area(client_area, pages[index]);
        if (PtInRect(&button, position))
        {
            text = page_descriptions[index];
            return true;
        }
    }

    const RECT toolbar_buttons[]{
        molecule_tool_area(client_area),
        simulation_tool_area(client_area),
        save_project_tool_area(client_area),
        graphics_tool_area(client_area)};
    const wchar_t* toolbar_descriptions[]{
        L"Включает режим размещения нового атома в сцене.",
        L"Запускает или останавливает движение молекул.",
        L"Сохраняет текущее состояние проекта.",
        L"Настройки графики, отображения и проекта."};
    for (std::size_t index = 0; interface_window && toolbar_visible &&
         index < std::size(toolbar_buttons); ++index)
    {
        button = toolbar_buttons[index];
        if (PtInRect(&button, position))
        {
            text = toolbar_descriptions[index];
            return true;
        }
    }

    if (interface_window && toolbar_visible)
    {
        const RECT time_slider = time_flow_slider_area(client_area);
        if (PtInRect(&time_slider, position))
        {
            return set_area_description(
                L"Скорость симуляционного времени: перетащите ползунок, "
                L"чтобы замедлить или ускорить ход эксперимента.");
        }
        const RECT toolbar = toolbar_area(client_area);
        if (PtInRect(&toolbar, position))
        {
            return set_area_description(
                L"Верхняя панель: управление симуляцией, временем, "
                L"настройками и количеством частиц.");
        }
    }

    if (interface_window && tools_panel_visible)
    {
        const RECT panel = tools_panel_area(client_area);
        const RECT close_button{
            panel.right - 34, panel.top, panel.right - 4, panel.top + 38};
        if (PtInRect(&close_button, position))
        {
            button = close_button;
            text = L"Закрывает открытую панель инструментов.";
            return true;
        }

        const wchar_t* descriptions[17]{};
        int row_count = 0;
        if (workspace_page == WorkspacePage::objects)
        {
            row_count = 17;
            const wchar_t* object_descriptions[]{
                L"Включает размещение атомов выбранного элемента щелчком по сцене.",
                L"Создаёт связь: выберите две молекулы по очереди.",
                L"Выбирает режим выбора, перетаскивания или приложения силы.",
                L"Фиксирует выбранные молекулы на месте или снова разрешает движение.",
                L"Включает выбор нескольких молекул для групповых действий.",
                L"Включает размещение квадратной решётки выбранного размера.",
                L"Добавляет в сценарий новый шаг воздействия или создания решётки.",
                L"Запускает или останавливает последовательность шагов сценария.",
                L"Удаляет все шаги из текущего сценария.",
                L"Включает рисование линии в 2D или плоскости в 3D.",
                L"Переключает симуляцию между двумерным и трёхмерным режимом.",
                L"Открывает таблицу элементов для выбора атома.",
                L"Включает выделение нескольких атомов обводкой мышью.",
                L"Открывает действия удаления выбранных или всех объектов.",
                L"Задаёт постоянную внешнюю силу выбранным молекулам.",
                L"Снимает постоянную внешнюю силу с выбранных молекул.",
                L"Отменяет последнее создание, удаление или перемещение частиц."};
            std::copy(std::begin(object_descriptions),
                std::end(object_descriptions), descriptions);
        }
        else if (workspace_page == WorkspacePage::settings)
        {
            row_count = 13;
            const wchar_t* settings_descriptions[]{
                L"Применяет стиль «Глубокий космос» к сцене и интерфейсу.",
                L"Применяет светлую холодную палитру «Арктика».",
                L"Применяет зелёную палитру «Лес».",
                L"Применяет тёплую палитру «Янтарь».",
                L"Применяет фиолетовую палитру «Орхидея».",
                L"Переключает уровень детализации от быстрого к качественному.",
                L"Показывает или скрывает координатную сетку сцены.",
                L"Открывает графики параметров симуляции.",
                L"Открывает дополнительные настройки отображения и проекта.",
                L"Автоматически подбирает настройки под этот компьютер.",
                L"Закрывает и заново запускает приложение.",
                L"Переключает язык всего интерфейса между русским и английским.",
                L"Повторно показывает краткую инструкцию для новых пользователей."};
            std::copy(std::begin(settings_descriptions),
                std::end(settings_descriptions), descriptions);
        }
        else if (workspace_page == WorkspacePage::dynamics)
        {
            row_count = 7;
            const wchar_t* dynamics_descriptions[]{
                L"Переключает выбор молекул, пружинное перетаскивание и силу.",
                L"Выбирает способ регулирования температуры системы.",
                L"Переключает алгоритм интегрирования движения.",
                L"Выбирает точный или ускоренный расчёт взаимодействия зарядов.",
                L"Включает или отключает отражающие границы симуляции.",
                L"Включает или отключает гравитацию по оси Z.",
                L"Открывает запись и просмотр графиков симуляции."};
            std::copy(std::begin(dynamics_descriptions),
                std::end(dynamics_descriptions), descriptions);
        }
        else if (workspace_page == WorkspacePage::experiments)
        {
            row_count = 10;
            const wchar_t* experiment_descriptions[]{
                L"Открывает таблицу для выбора химического элемента.",
                L"Назначает выбранный элемент всем выбранным молекулам.",
                L"Изменяет физические параметры выбранной группы частиц.",
                L"Задаёт выбранным молекулам случайные тепловые скорости.",
                L"Обнуляет скорости выбранных молекул.",
                L"Меняет знак заряда выбранных молекул.",
                L"Создаёт демонстрационный образец газа.",
                L"Создаёт пару ионов с противоположными зарядами.",
                L"Создаёт учебную модель молекулы воды H₂O с двумя связями.",
                L"Создаёт чередующуюся ионную решётку NaCl."};
            std::copy(std::begin(experiment_descriptions),
                std::end(experiment_descriptions), descriptions);
        }

        for (int row = 0; row < row_count; ++row)
        {
            button = tools_panel_button_area(client_area, row);
            if (PtInRect(&button, position) && descriptions[row] != nullptr)
            {
                text = descriptions[row];
                return true;
            }
        }
        if (PtInRect(&panel, position))
        {
            const wchar_t* description =
                workspace_page == WorkspacePage::objects
                ? L"Панель объектов: инструменты размещения, выбора и "
                    L"редактирования молекул."
                : workspace_page == WorkspacePage::thermodynamics
                ? L"Показатели термодинамики и энергии текущей системы."
                : workspace_page == WorkspacePage::dynamics
                ? L"Параметры, определяющие интегрирование и динамику системы."
                : workspace_page == WorkspacePage::model_info
                ? L"Описание модели и физических ограничений симуляции."
                : workspace_page == WorkspacePage::settings
                ? L"Настройки внешнего вида, окна и качества отображения."
                : workspace_page == WorkspacePage::experiments
                ? L"Лабораторные инструменты и операции над группами частиц."
                : L"Инструменты выбранного раздела интерфейса.";
            return set_area_description(description);
        }
    }

    const RECT rail{client_area.left,
        client_area.top + (toolbar_visible ? toolbar_height : 0),
        client_area.left + workspace_rail_width, client_area.bottom};
    if (interface_window && PtInRect(&rail, position))
    {
        return set_area_description(
            L"Боковая панель разделов: объекты, динамика, термодинамика, "
            L"настройки, лаборатория и информация о модели.");
    }

    if (interface_window && footer_visible)
    {
        const RECT footer = footer_area(client_area);
        if (PtInRect(&footer, position))
        {
            return set_area_description(
                L"Строка состояния: физические показатели, FPS, время "
                L"кадра и информация о графическом адаптере.");
        }
    }

    if (window == main_window)
    {
        const RECT scene = scene_area(client_area);
        if (PtInRect(&scene, position))
        {
            const RECT fps_box{scene.right - 104, scene.top + 12,
                scene.right - 12, scene.top + 54};
            if (fps_overlay_visible && PtInRect(&fps_box, position))
            {
                button = fps_box;
                text = L"Индикатор FPS показывает частоту отрисовки "
                    L"кадров сцены.";
                return true;
            }
            return set_area_description(
                L"Рабочая область симуляции: здесь отображаются молекулы. "
                L"Колесо меняет масштаб, правая кнопка вращает камеру, "
                L"средняя кнопка перемещает вид.");
        }
    }
    return false;
}

COLORREF hovered_button_color(COLORREF base_color)
{
    constexpr double hover_mix = 0.18;
    return RGB(
        static_cast<BYTE>(GetRValue(base_color) * (1.0 - hover_mix) +
            GetRValue(x_axis_color) * hover_mix),
        static_cast<BYTE>(GetGValue(base_color) * (1.0 - hover_mix) +
            GetGValue(x_axis_color) * hover_mix),
        static_cast<BYTE>(GetBValue(base_color) * (1.0 - hover_mix) +
            GetBValue(x_axis_color) * hover_mix));
}

bool pointer_over_button(const RECT& button)
{
    return PtInRect(&button, workspace_pointer_position) != FALSE;
}

void draw_line(HDC device_context, int x1, int y1, int x2, int y2,
    COLORREF color, int width = 1);

void draw_button_chrome(
    HDC context, const RECT& area, bool active, bool hovered)
{
    const COLORREF outline = active || hovered ? x_axis_color : border_color;
    draw_line(context, area.left, area.top, area.right, area.top, outline);
    draw_line(context, area.left, area.bottom - 1,
        area.right, area.bottom - 1, border_color);
    draw_line(context, area.left, area.top, area.left, area.bottom,
        outline, active ? 3 : 1);
    draw_line(context, area.right - 1, area.top,
        area.right - 1, area.bottom, border_color);
    if (active)
    {
        draw_line(context, area.left + 4, area.top + 1,
            area.right - 4, area.top + 1, x_axis_color);
    }
}

void start_button_ripple(HWND window, const RECT& area, POINT origin)
{
    if (window == nullptr || area.right <= area.left ||
        area.bottom <= area.top)
    {
        return;
    }

    BOOL client_animation_enabled = TRUE;
    if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0,
            &client_animation_enabled, 0) &&
        !client_animation_enabled)
    {
        return;
    }

    button_ripple.window = window;
    button_ripple.area = area;
    button_ripple.origin = origin;
    button_ripple.started_at = GetTickCount64();
    button_ripple.active = true;
    if (SetTimer(window, button_ripple_timer_id, 16, nullptr) == 0)
    {
        button_ripple.active = false;
        return;
    }
    InvalidateRect(window, &area, FALSE);
}

void draw_button_ripple(HDC context, const RECT& area)
{
    if (!button_ripple.active ||
        area.left != button_ripple.area.left ||
        area.top != button_ripple.area.top ||
        area.right != button_ripple.area.right ||
        area.bottom != button_ripple.area.bottom)
    {
        return;
    }

    const std::uint64_t elapsed = GetTickCount64() - button_ripple.started_at;
    const double progress = (std::min)(1.0,
        static_cast<double>(elapsed) / button_ripple_duration_ms);
    const double intensity = 1.0 - progress;
    const COLORREF color = RGB(
        static_cast<BYTE>(GetRValue(surface_color) +
            (GetRValue(x_axis_color) - GetRValue(surface_color)) *
                intensity),
        static_cast<BYTE>(GetGValue(surface_color) +
            (GetGValue(x_axis_color) - GetGValue(surface_color)) *
                intensity),
        static_cast<BYTE>(GetBValue(surface_color) +
            (GetBValue(x_axis_color) - GetBValue(surface_color)) *
                intensity));
    const int maximum_radius = (std::max)(
        area.right - area.left, area.bottom - area.top);
    const int radius = 3 + static_cast<int>(progress * maximum_radius);
    const int saved_context = SaveDC(context);
    if (saved_context == 0)
    {
        return;
    }
    IntersectClipRect(context, area.left + 1, area.top + 1,
        area.right - 1, area.bottom - 1);
    HPEN pen = CreatePen(PS_SOLID, 1, color);
    if (pen != nullptr)
    {
        HGDIOBJ previous_pen = SelectObject(context, pen);
        HGDIOBJ previous_brush =
            SelectObject(context, GetStockObject(HOLLOW_BRUSH));
        Ellipse(context,
            button_ripple.origin.x - radius,
            button_ripple.origin.y - radius,
            button_ripple.origin.x + radius,
            button_ripple.origin.y + radius);
        SelectObject(context, previous_brush);
        SelectObject(context, previous_pen);
        DeleteObject(pen);
    }
    RestoreDC(context, saved_context);
}

void fill_rectangle(HDC device_context, const RECT& area, COLORREF color);
void draw_text(HDC device_context, const wchar_t* text, RECT area,
    COLORREF color, HFONT font, UINT alignment = DT_LEFT);

void draw_icon(HDC context, RECT area, int icon, COLORREF color)
{
    HPEN pen = CreatePen(PS_SOLID, 2, color);
    HPEN previous = static_cast<HPEN>(SelectObject(context, pen));
    HBRUSH previous_brush = static_cast<HBRUSH>(
        SelectObject(context, GetStockObject(HOLLOW_BRUSH)));
    const int cx = (area.left + area.right) / 2;
    const int cy = (area.top + area.bottom) / 2;
    switch (icon)
    {
    case 0:
        Ellipse(context, cx - 7, cy - 7, cx + 7, cy + 7);
        MoveToEx(context, cx - 12, cy, nullptr);
        LineTo(context, cx + 12, cy);
        MoveToEx(context, cx, cy - 12, nullptr);
        LineTo(context, cx, cy + 12);
        break;
    case 1:
        MoveToEx(context, cx, cy - 9, nullptr);
        LineTo(context, cx, cy + 4);
        Ellipse(context, cx - 5, cy + 2, cx + 5, cy + 12);
        Ellipse(context, cx - 3, cy - 12, cx + 3, cy - 6);
        break;
    case 2:
        MoveToEx(context, cx - 10, cy + 8, nullptr);
        LineTo(context, cx - 4, cy + 1);
        LineTo(context, cx + 1, cy + 5);
        LineTo(context, cx + 9, cy - 8);
        break;
    case 3:
        Ellipse(context, cx - 11, cy - 5, cx + 11, cy + 5);
        Ellipse(context, cx - 5, cy - 11, cx + 5, cy + 11);
        Ellipse(context, cx - 2, cy - 2, cx + 2, cy + 2);
        break;
    case 4:
        Ellipse(context, cx - 6, cy - 6, cx + 6, cy + 6);
        for (int angle = 0; angle < 8; ++angle)
        {
            const double radians = angle * pi / 4.0;
            MoveToEx(context,
                cx + static_cast<int>(std::cos(radians) * 8.0),
                cy + static_cast<int>(std::sin(radians) * 8.0), nullptr);
            LineTo(context,
                cx + static_cast<int>(std::cos(radians) * 12.0),
                cy + static_cast<int>(std::sin(radians) * 12.0));
        }
        break;
    case 5:
        if (simulation_running)
        {
            MoveToEx(context, cx - 5, cy - 8, nullptr);
            LineTo(context, cx - 5, cy + 8);
            MoveToEx(context, cx + 5, cy - 8, nullptr);
            LineTo(context, cx + 5, cy + 8);
        }
        else
        {
            POINT triangle[]{
                {cx - 6, cy - 9}, {cx + 9, cy}, {cx - 6, cy + 9}};
            Polygon(context, triangle, 3);
        }
        break;
    case 6:
        Ellipse(context, cx - 8, cy - 10, cx + 8, cy + 6);
        MoveToEx(context, cx - 6, cy + 6, nullptr);
        LineTo(context, cx - 3, cy + 11);
        LineTo(context, cx + 3, cy + 11);
        LineTo(context, cx + 6, cy + 6);
        MoveToEx(context, cx, cy - 15, nullptr);
        LineTo(context, cx, cy - 10);
        MoveToEx(context, cx - 12, cy - 5, nullptr);
        LineTo(context, cx - 8, cy - 3);
        MoveToEx(context, cx + 12, cy - 5, nullptr);
        LineTo(context, cx + 8, cy - 3);
        break;
    }
    SelectObject(context, previous_brush);
    SelectObject(context, previous);
    DeleteObject(pen);
}

const wchar_t* workspace_page_title(WorkspacePage page)
{
    switch (page)
    {
    case WorkspacePage::objects:
        return localized_text(L"СЦЕНА", L"SCENE");
    case WorkspacePage::thermodynamics:
        return localized_text(L"АНАЛИЗ", L"ANALYSIS");
    case WorkspacePage::dynamics:
        return localized_text(L"ДИНАМИКА", L"DYNAMICS");
    case WorkspacePage::model_info:
        return localized_text(L"МОДЕЛЬ", L"MODEL");
    case WorkspacePage::settings:
        return localized_text(L"НАСТРОЙКИ", L"SETTINGS");
    case WorkspacePage::experiments:
        return localized_text(L"ОПЫТЫ", L"EXPERIMENTS");
    case WorkspacePage::calculator:
        return localized_text(L"КАЛЬКУЛЯТОР", L"CALCULATOR");
    default: return L"";
    }
}

const wchar_t* workspace_page_hint(WorkspacePage page)
{
    switch (page)
    {
    case WorkspacePage::objects:
        return localized_text(L"Инструменты сцены", L"Scene tools");
    case WorkspacePage::thermodynamics:
        return localized_text(L"Показатели и графики", L"Metrics and charts");
    case WorkspacePage::dynamics:
        return localized_text(L"Параметры симуляции", L"Simulation settings");
    case WorkspacePage::model_info:
        return localized_text(L"Точность и ограничения", L"Accuracy and limits");
    case WorkspacePage::settings:
        return localized_text(L"Оформление и окно", L"Appearance and window");
    case WorkspacePage::experiments:
        return localized_text(L"Наборы и действия", L"Samples and actions");
    case WorkspacePage::calculator:
        return localized_text(L"Высшая математика и физика",
            L"Math and physics");
    default: return L"";
    }
}

COLORREF hovered_button_color(COLORREF base_color);

void draw_workspace_rail(HDC context, const RECT& client_area)
{
    RECT rail{client_area.left,
        client_area.top + (toolbar_visible ? toolbar_height : 0),
        client_area.left + workspace_rail_width, client_area.bottom};
    fill_rectangle(context, rail, toolbar_color);
    draw_line(context, rail.right - 1, rail.top,
        rail.right - 1, rail.bottom, border_color);
    const WorkspacePage pages[]{
        WorkspacePage::objects,
        WorkspacePage::dynamics,
        WorkspacePage::experiments,
        WorkspacePage::thermodynamics,
        WorkspacePage::model_info,
        WorkspacePage::settings};
    const int icons[]{0, 2, 6, 1, 3, 4};
    for (std::size_t index = 0; index < std::size(pages); ++index)
    {
        const RECT button = workspace_category_area(client_area, pages[index]);
        const bool active = workspace_page == pages[index];
        const bool hovered = PtInRect(&button, workspace_pointer_position) != FALSE;
        if (active || hovered)
        {
            fill_rectangle(context, button,
                active ? active_surface_color
                       : hovered_button_color(surface_color));
        }
        draw_button_chrome(context, button, active, hovered);
        draw_button_ripple(context, button);
        const RECT icon_area{button.left + 8, button.top + 6,
            button.right - 8, button.top + 42};
        draw_icon(context, icon_area, icons[index],
            active ? x_axis_color : muted_text_color);
        draw_text(context, workspace_page_title(pages[index]),
            RECT{button.left + 2, button.top + 44,
                button.right - 2, button.bottom - 4},
            active ? x_axis_color : muted_text_color,
            small_font, DT_CENTER | DT_VCENTER);
    }
}

bool create_overlay_fonts(int dpi = 96)
{
    title_font = CreateFontW(-MulDiv(16, dpi, 96), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    small_font = CreateFontW(-MulDiv(10, dpi, 96), 0, 0, 0, FW_MEDIUM, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    button_font = CreateFontW(-MulDiv(12, dpi, 96), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    status_font = CreateFontW(-MulDiv(11, dpi, 96), 0, 0, 0, FW_MEDIUM, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    return title_font != nullptr && small_font != nullptr &&
        button_font != nullptr && status_font != nullptr;
}

void destroy_overlay_fonts()
{
    if (title_font != nullptr)
    {
        DeleteObject(title_font);
        title_font = nullptr;
    }
    if (small_font != nullptr)
    {
        DeleteObject(small_font);
        small_font = nullptr;
    }
    if (button_font != nullptr)
    {
        DeleteObject(button_font);
        button_font = nullptr;
    }
    if (status_font != nullptr)
    {
        DeleteObject(status_font);
        status_font = nullptr;
    }
}

void invalidate_simulation_ui(HWND window, bool toolbar)
{
    RECT client_area{};
    GetClientRect(window, &client_area);
    const RECT scene = scene_area(client_area);
    InvalidateRect(window, &scene, FALSE);
    const RECT status = status_bar_area(client_area);
    InvalidateRect(window, &status, FALSE);
    if (footer_visible)
    {
        const RECT footer = footer_area(client_area);
        InvalidateRect(window, &footer, FALSE);
    }
    if (toolbar && toolbar_visible)
    {
        const RECT molecule = molecule_tool_area(client_area);
        const RECT simulation = simulation_tool_area(client_area);
        const RECT save = save_project_tool_area(client_area);
        const RECT settings = graphics_tool_area(client_area);
        InvalidateRect(window, &molecule, FALSE);
        InvalidateRect(window, &simulation, FALSE);
        InvalidateRect(window, &save, FALSE);
        InvalidateRect(window, &settings, FALSE);
    }
    if (tools_panel_visible)
    {
        const RECT tools = tools_panel_area(client_area);
        InvalidateRect(window, &tools, FALSE);
    }
}

void fill_rectangle(HDC device_context, const RECT& area, COLORREF color)
{
    HBRUSH brush = CreateSolidBrush(color);
    FillRect(device_context, &area, brush);
    DeleteObject(brush);
}

void draw_line(HDC device_context, int x1, int y1, int x2, int y2,
    COLORREF color, int width)
{
    HPEN pen = CreatePen(PS_SOLID, width, color);
    HPEN previous_pen = static_cast<HPEN>(SelectObject(device_context, pen));
    MoveToEx(device_context, x1, y1, nullptr);
    LineTo(device_context, x2, y2);
    SelectObject(device_context, previous_pen);
    DeleteObject(pen);
}

void draw_rounded_surface(HDC device_context, const RECT& area,
    COLORREF fill_color, COLORREF outline_color, int radius = 12)
{
    HBRUSH brush = CreateSolidBrush(fill_color);
    HPEN pen = CreatePen(PS_SOLID, 1, outline_color);
    if (brush == nullptr || pen == nullptr)
    {
        if (brush != nullptr)
        {
            DeleteObject(brush);
        }
        if (pen != nullptr)
        {
            DeleteObject(pen);
        }
        return;
    }

    HGDIOBJ previous_brush = SelectObject(device_context, brush);
    HGDIOBJ previous_pen = SelectObject(device_context, pen);
    RoundRect(device_context, area.left, area.top, area.right, area.bottom,
        radius, radius);
    SelectObject(device_context, previous_pen);
    SelectObject(device_context, previous_brush);
    DeleteObject(pen);
    DeleteObject(brush);
}

void draw_text(HDC device_context, const wchar_t* text, RECT area,
    COLORREF color, HFONT font, UINT alignment)
{
    text = translate_ui_text(text);
    HFONT previous_font = static_cast<HFONT>(SelectObject(device_context, font));
    SetBkMode(device_context, TRANSPARENT);
    SetTextColor(device_context, color);
    UINT flags = alignment | DT_NOPREFIX;
    if ((alignment & DT_WORDBREAK) != 0)
    {
        flags |= DT_TOP;
    }
    else
    {
        flags |= DT_SINGLELINE | DT_VCENTER;
    }
    DrawTextW(device_context, text, -1, &area,
        flags);
    SelectObject(device_context, previous_font);
}

void draw_filled_circle(HDC device_context, int x, int y, int radius,
    COLORREF fill, COLORREF outline)
{
    HPEN pen = CreatePen(PS_SOLID, 1, outline);
    HBRUSH brush = CreateSolidBrush(fill);
    HPEN previous_pen = static_cast<HPEN>(SelectObject(device_context, pen));
    HBRUSH previous_brush = static_cast<HBRUSH>(SelectObject(device_context, brush));
    Ellipse(device_context, x - radius, y - radius, x + radius + 1, y + radius + 1);
    SelectObject(device_context, previous_brush);
    SelectObject(device_context, previous_pen);
    DeleteObject(brush);
    DeleteObject(pen);
}

CameraBasis camera_basis()
{
    const double cos_pitch = std::cos(camera_state.pitch);
    const Vec3 offset{
        camera_state.distance * cos_pitch * std::cos(camera_state.yaw),
        camera_state.distance * cos_pitch * std::sin(camera_state.yaw),
        camera_state.distance * std::sin(camera_state.pitch)};
    const Vec3 eye = camera_state.target + offset;
    const Vec3 forward = normalized(camera_state.target - eye);
    const Vec3 world_up = std::abs(forward.z) > 0.98
        ? Vec3{0.0, 1.0, 0.0} : Vec3{0.0, 0.0, 1.0};
    const Vec3 right = normalized(cross(forward, world_up));
    const Vec3 up = normalized(cross(right, forward));
    return CameraBasis{eye, forward, right, up};
}

void cache_force_arrow(Vec3 origin, Vec3 force)
{
    const double magnitude_squared = dot(force, force);
    if (magnitude_squared < 1e-18)
    {
        cached_force_arrow.visible = false;
        return;
    }

    const Vec3 direction = force * (1.0 / std::sqrt(magnitude_squared));
    const double arrow_length = (std::min)(5.0,
        std::sqrt(magnitude_squared) * 0.05);
    const Vec3 endpoint = origin + direction * arrow_length;
    const CameraBasis basis = camera_basis();
    Vec3 side = normalized(cross(direction, basis.forward));
    if (dot(side, side) < 1e-12)
    {
        side = normalized(cross(direction, basis.up));
    }
    const double head_length = (std::min)(0.25, arrow_length * 0.3);
    const Vec3 head_base = endpoint - direction * head_length;
    const Vec3 wing = side * (head_length * 0.55);
    cached_force_arrow.vertices = {
        origin, endpoint,
        endpoint, head_base + wing,
        endpoint, head_base - wing};
    cached_force_arrow.visible = true;
}

bool screen_to_plane(const RECT& client_area, POINT screen, double plane_z,
    Vec3& position)
{
    const RECT area = scene_area(client_area);
    if (area.right <= area.left || area.bottom <= area.top ||
        !PtInRect(&area, screen))
    {
        return false;
    }

    const CameraBasis basis = camera_basis();
    const double width = static_cast<double>(area.right - area.left);
    const double height = static_cast<double>(area.bottom - area.top);
    const double aspect = width / height;
    const double tan_half_fov = std::tan(field_of_view * pi / 360.0);
    const double ndc_x =
        (2.0 * (screen.x - area.left) / width - 1.0) * aspect * tan_half_fov;
    const double ndc_y =
        (1.0 - 2.0 * (screen.y - area.top) / height) * tan_half_fov;
    const Vec3 ray = normalized(basis.forward +
        basis.right * ndc_x + basis.up * ndc_y);

    if (std::abs(ray.z) < 1e-6)
    {
        return false;
    }

    const double distance = (plane_z - basis.eye.z) / ray.z;
    if (distance <= 0.0)
    {
        return false;
    }

    const Vec3 intersection = basis.eye + ray * distance;
    position = Vec3{intersection.x, intersection.y, plane_z};
    return true;
}

bool world_to_screen(const RECT& client_area, Vec3 position, POINT& screen,
    double& depth)
{
    const RECT area = scene_area(client_area);
    const CameraBasis basis = camera_basis();
    const Vec3 relative = position - basis.eye;
    depth = dot(relative, basis.forward);
    if (depth <= 0.1)
    {
        return false;
    }

    const double aspect = static_cast<double>(area.right - area.left) /
        static_cast<double>(area.bottom - area.top);
    const double tan_half_fov = std::tan(field_of_view * pi / 360.0);
    const double ndc_x = dot(relative, basis.right) /
        (depth * tan_half_fov * aspect);
    const double ndc_y = dot(relative, basis.up) /
        (depth * tan_half_fov);
    screen.x = static_cast<LONG>(std::lround(
        area.left + (ndc_x + 1.0) * (area.right - area.left) * 0.5));
    screen.y = static_cast<LONG>(std::lround(
        area.top + (1.0 - ndc_y) * (area.bottom - area.top) * 0.5));
    return true;
}

std::uint64_t pick_molecule(const RECT& client_area, POINT screen)
{
    const RECT area = scene_area(client_area);
    if (!PtInRect(&area, screen))
    {
        return 0;
    }

    std::uint64_t selected_id = 0;
    double nearest_depth = camera_maximum_distance;
    const double pixels_per_unit =
        static_cast<double>(area.bottom - area.top) /
        (2.0 * std::tan(field_of_view * pi / 360.0));
    const auto& particles = simulation_engine.particles();
    for (std::size_t index = 0; index < particles.size(); ++index)
    {
        const Vec3 position = particles[index].position;
        POINT center{};
        double depth = 0.0;
        if (!world_to_screen(client_area, position, center, depth))
        {
            continue;
        }
        const double screen_radius =
            particle_display_radius(particles[index].sigma) *
                pixels_per_unit / depth + 5.0;
        const double dx = static_cast<double>(screen.x - center.x);
        const double dy = static_cast<double>(screen.y - center.y);
        if (dx * dx + dy * dy <= screen_radius * screen_radius &&
            depth < nearest_depth)
        {
            nearest_depth = depth;
            selected_id = static_cast<std::uint64_t>(index + 1);
        }
    }

    return selected_id;
}

void set_camera_viewport(const RECT& client_area)
{
    const RECT area = scene_area(client_area);
    const int height = static_cast<int>(client_area.bottom - client_area.top);
    glViewport(
        static_cast<GLint>(area.left),
        static_cast<GLint>(height - area.bottom),
        static_cast<GLsizei>(area.right - area.left),
        static_cast<GLsizei>(area.bottom - area.top));
}

void set_camera_matrices(const RECT& client_area)
{
    const RECT area = scene_area(client_area);
    const double width = static_cast<double>(area.right - area.left);
    const double height = (std::max)(1.0,
        static_cast<double>(area.bottom - area.top));
    const double near_plane = 0.1;
    const double far_plane = 1200.0;
    const double top = near_plane * std::tan(field_of_view * pi / 360.0);

    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glFrustum(-top * width / height, top * width / height,
        -top, top, near_plane, far_plane);

    const CameraBasis basis = camera_basis();
    const GLdouble view_matrix[]{
        basis.right.x, basis.up.x, -basis.forward.x, 0.0,
        basis.right.y, basis.up.y, -basis.forward.y, 0.0,
        basis.right.z, basis.up.z, -basis.forward.z, 0.0,
        0.0, 0.0, 0.0, 1.0};
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glMultMatrixd(view_matrix);
    glTranslated(-basis.eye.x, -basis.eye.y, -basis.eye.z);
}

double grid_extent()
{
    return (std::clamp)(camera_state.distance * 1.75, 30.0, 180.0);
}

void draw_grid()
{
    if (!grid_visible)
    {
        return;
    }

    const double extent = grid_extent();
    const double minimum_x = camera_state.target.x - extent;
    const double maximum_x = camera_state.target.x + extent;
    const double minimum_y = camera_state.target.y - extent;
    const double maximum_y = camera_state.target.y + extent;
    const int first_x = static_cast<int>(std::floor(minimum_x));
    const int last_x = static_cast<int>(std::ceil(maximum_x));
    const int first_y = static_cast<int>(std::floor(minimum_y));
    const int last_y = static_cast<int>(std::ceil(maximum_y));
    const int line_step =
        graphics_quality == GraphicsQuality::performance ? 2 : 1;

    glDisable(GL_LIGHTING);
    glLineWidth(1.0F);
    glBegin(GL_LINES);
    for (int x = first_x; x <= last_x; ++x)
    {
        if (x % line_step != 0)
        {
            continue;
        }
        const bool major = x % 5 == 0;
        const double shade = major ? 1.0 : 0.68;
        glColor4ub(
            static_cast<GLubyte>(GetRValue(border_color) * shade),
            static_cast<GLubyte>(GetGValue(border_color) * shade),
            static_cast<GLubyte>(GetBValue(border_color) * shade), 255);
        glVertex3d(x, minimum_y, 0.0);
        glVertex3d(x, maximum_y, 0.0);
    }
    for (int y = first_y; y <= last_y; ++y)
    {
        if (y % line_step != 0)
        {
            continue;
        }
        const bool major = y % 5 == 0;
        const double shade = major ? 1.0 : 0.68;
        glColor4ub(
            static_cast<GLubyte>(GetRValue(border_color) * shade),
            static_cast<GLubyte>(GetGValue(border_color) * shade),
            static_cast<GLubyte>(GetBValue(border_color) * shade), 255);
        glVertex3d(minimum_x, y, 0.0);
        glVertex3d(maximum_x, y, 0.0);
    }
    glEnd();

    glLineWidth(2.0F);
    glBegin(GL_LINES);
    glColor3ub(GetRValue(x_axis_color), GetGValue(x_axis_color),
        GetBValue(x_axis_color));
    glVertex3d(minimum_x, 0.0, 0.025);
    glVertex3d(maximum_x, 0.0, 0.025);
    glColor3ub(GetRValue(y_axis_color), GetGValue(y_axis_color),
        GetBValue(y_axis_color));
    glVertex3d(0.0, minimum_y, 0.025);
    glVertex3d(0.0, maximum_y, 0.025);
    glColor3ub(GetRValue(z_axis_color), GetGValue(z_axis_color),
        GetBValue(z_axis_color));
    if (!simulation_engine.config().two_dimensional)
    {
        glVertex3d(0.0, 0.0, 0.025);
        glVertex3d(0.0, 0.0, extent);
    }
    glEnd();
    glLineWidth(1.0F);
}

void draw_simulation_boundaries()
{
    const auto& config = simulation_engine.config();
    if (config.boundary_mode == simulation::BoundaryMode::none)
    {
        return;
    }

    const double low = config.boundary_min;
    const double high = config.boundary_max;
    const Vec3 corners[]{
        {low, low, low}, {high, low, low}, {high, high, low}, {low, high, low},
        {low, low, high}, {high, low, high}, {high, high, high}, {low, high, high}};
    constexpr int edges[][2]{
        {0, 1}, {1, 2}, {2, 3}, {3, 0},
        {4, 5}, {5, 6}, {6, 7}, {7, 4},
        {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    glDisable(GL_LIGHTING);
    glLineWidth(1.5F);
    const COLORREF boundary_color =
        config.boundary_mode == simulation::BoundaryMode::soft
        ? z_axis_color : y_axis_color;
    glColor3ub(GetRValue(boundary_color), GetGValue(boundary_color),
        GetBValue(boundary_color));
    glBegin(GL_LINES);
    for (const auto& edge : edges)
    {
        const Vec3 first = corners[edge[0]];
        const Vec3 second = corners[edge[1]];
        glVertex3d(first.x, first.y, first.z);
        glVertex3d(second.x, second.y, second.z);
    }
    glEnd();
    glLineWidth(1.0F);
}

void draw_walls()
{
    const bool two_dimensional =
        simulation_engine.config().two_dimensional;
    glDisable(GL_LIGHTING);
    glLineWidth(3.0F);
    glColor3ub(GetRValue(x_axis_color), GetGValue(x_axis_color),
        GetBValue(x_axis_color));
    glBegin(GL_LINES);
    for (const simulation::Wall& wall : simulation_engine.walls())
    {
        if (wall.plane == two_dimensional)
        {
            continue;
        }
        if (wall.plane)
        {
            glVertex3d(wall.start.x, wall.start.y, wall.start.z);
            glVertex3d(wall.end.x, wall.start.y, wall.start.z);
            glVertex3d(wall.end.x, wall.start.y, wall.start.z);
            glVertex3d(wall.end.x, wall.end.y, wall.start.z);
            glVertex3d(wall.end.x, wall.end.y, wall.start.z);
            glVertex3d(wall.start.x, wall.end.y, wall.start.z);
            glVertex3d(wall.start.x, wall.end.y, wall.start.z);
            glVertex3d(wall.start.x, wall.start.y, wall.start.z);
        }
        else
        {
            glVertex3d(wall.start.x, wall.start.y, wall.start.z + 0.03);
            glVertex3d(wall.end.x, wall.end.y, wall.end.z + 0.03);
        }
    }
    glEnd();
    if (wall_tool_active && wall_dragging)
    {
        glColor3ub(GetRValue(z_axis_color), GetGValue(z_axis_color),
            GetBValue(z_axis_color));
        glBegin(GL_LINES);
        if (two_dimensional)
        {
            glVertex3d(wall_start.x, wall_start.y, 0.04);
            glVertex3d(wall_end.x, wall_end.y, 0.04);
        }
        else
        {
            glVertex3d(wall_start.x, wall_start.y, wall_start.z);
            glVertex3d(wall_end.x, wall_start.y, wall_start.z);
            glVertex3d(wall_end.x, wall_start.y, wall_start.z);
            glVertex3d(wall_end.x, wall_end.y, wall_start.z);
            glVertex3d(wall_end.x, wall_end.y, wall_start.z);
            glVertex3d(wall_start.x, wall_end.y, wall_start.z);
            glVertex3d(wall_start.x, wall_end.y, wall_start.z);
            glVertex3d(wall_start.x, wall_start.y, wall_start.z);
        }
        glEnd();
    }
    glLineWidth(1.0F);
}

COLORREF particle_display_color(const simulation::Particle& particle)
{
    if (particle.charge > 0.0)
    {
        return RGB(225, 132, 110);
    }
    if (particle.charge < 0.0)
    {
        return RGB(151, 154, 232);
    }
    return element_color(particle.atomic_number);
}

void draw_particle_trails()
{
    const std::size_t particle_count = simulation_engine.particles().size();
    particle_trails.sync_particle_count(particle_count);

    if (!particle_trails.enabled() || particle_trails.trail_count() == 0)
    {
        return;
    }

    ui::TrailColor colors[ui::ParticleTrailSystem::maximum_trails]{};
    const auto& particles = simulation_engine.particles();
    const std::size_t trail_count = particle_trails.trail_count();
    for (std::size_t trail = 0; trail < trail_count; ++trail)
    {
        const std::size_t index = particle_trails.particle_index(trail);
        if (index >= particles.size())
        {
            continue;
        }
        const COLORREF color = particle_display_color(particles[index]);
        colors[trail] = ui::TrailColor{GetRValue(color), GetGValue(color),
            GetBValue(color)};
    }
    particle_trails.draw(colors, trail_count);
}

void draw_sphere(const Vec3& center, double radius, bool preview = false,
    bool selected = false, double charge = 0.0, int atomic_number = 6,
    int detail_override = -1)
{
    int latitude_steps = 12;
    int longitude_steps = 18;
    if (graphics_quality == GraphicsQuality::performance)
    {
        latitude_steps = 8;
        longitude_steps = 12;
    }
    else if (graphics_quality == GraphicsQuality::quality)
    {
        latitude_steps = 20;
        longitude_steps = 30;
    }
    if (detail_override >= 0)
    {
        latitude_steps = sphere_latitude_steps[detail_override];
        longitude_steps = sphere_longitude_steps[detail_override];
    }
    if (preview)
    {
        glDisable(GL_LIGHTING);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glColor4ub(GetRValue(x_axis_color), GetGValue(x_axis_color),
            GetBValue(x_axis_color), 90);
    }
    else
    {
        glEnable(GL_LIGHTING);
        if (selected)
        {
            glColor3ub(GetRValue(x_axis_color), GetGValue(x_axis_color),
                GetBValue(x_axis_color));
        }
        else
        {
            const COLORREF color = charge > 0.0
                ? RGB(225, 132, 110)
                : charge < 0.0 ? RGB(151, 154, 232)
                               : element_color(atomic_number);
            glColor3ub(GetRValue(color), GetGValue(color), GetBValue(color));
        }
    }

    const int quality_index = detail_override >= 0
        ? detail_override
        : graphics_quality == GraphicsQuality::performance
        ? 0
        : graphics_quality == GraphicsQuality::quality ? 2 : 1;
    GLuint& sphere_list = sphere_display_lists[quality_index];
    if (sphere_list == 0)
    {
        sphere_list = glGenLists(1);
        if (sphere_list != 0)
        {
            glNewList(sphere_list, GL_COMPILE);
            for (int latitude = 0; latitude < latitude_steps; ++latitude)
            {
                const double low_phi =
                    -pi / 2.0 + pi * latitude / latitude_steps;
                const double high_phi =
                    -pi / 2.0 + pi * (latitude + 1) / latitude_steps;
                glBegin(GL_QUAD_STRIP);
                for (int longitude = 0; longitude <= longitude_steps;
                    ++longitude)
                {
                    const double theta =
                        2.0 * pi * longitude / longitude_steps;
                    for (const double phi : {low_phi, high_phi})
                    {
                        const Vec3 normal{
                            std::cos(phi) * std::cos(theta),
                            std::cos(phi) * std::sin(theta),
                            std::sin(phi)};
                        glNormal3d(normal.x, normal.y, normal.z);
                        glVertex3d(normal.x, normal.y, normal.z);
                    }
                }
                glEnd();
            }
            glEndList();
        }
    }
    if (sphere_list != 0)
    {
        glPushMatrix();
        glTranslated(center.x, center.y, center.z);
        glScaled(radius, radius, radius);
        glCallList(sphere_list);
        glPopMatrix();
    }
    else
    {
        for (int latitude = 0; latitude < latitude_steps; ++latitude)
        {
            const double low_phi =
                -pi / 2.0 + pi * latitude / latitude_steps;
            const double high_phi =
                -pi / 2.0 + pi * (latitude + 1) / latitude_steps;
            glBegin(GL_QUAD_STRIP);
            for (int longitude = 0; longitude <= longitude_steps;
                ++longitude)
            {
                const double theta = 2.0 * pi * longitude / longitude_steps;
                for (const double phi : {low_phi, high_phi})
                {
                    const Vec3 normal{
                        std::cos(phi) * std::cos(theta),
                        std::cos(phi) * std::sin(theta),
                        std::sin(phi)};
                    glNormal3d(normal.x, normal.y, normal.z);
                    glVertex3d(center.x + radius * normal.x,
                        center.y + radius * normal.y,
                        center.z + radius * normal.z);
                }
            }
            glEnd();
        }
    }

    if (preview)
    {
        glDisable(GL_BLEND);
    }
}

void draw_molecules(const RECT& client_area)
{
    const RECT area = scene_area(client_area);
    const double viewport_width =
        static_cast<double>((std::max)(1L, area.right - area.left));
    const double viewport_height =
        static_cast<double>((std::max)(1L, area.bottom - area.top));
    const double aspect = viewport_width / viewport_height;
    const double tan_half_fov = std::tan(field_of_view * pi / 360.0);
    const double horizontal_tangent = tan_half_fov * aspect;
    const double horizontal_radius_factor =
        std::sqrt(1.0 + horizontal_tangent * horizontal_tangent);
    const double vertical_radius_factor =
        std::sqrt(1.0 + tan_half_fov * tan_half_fov);
    const CameraBasis basis = camera_basis();
    constexpr double near_plane = 0.1;
    constexpr double far_plane = 1200.0;
    static std::vector<std::size_t> point_particle_indices;
    point_particle_indices.clear();

    const auto& particles = simulation_engine.particles();
    if (point_particle_indices.capacity() < particles.size())
    {
        point_particle_indices.reserve(particles.size());
    }

    for (std::size_t index = 0; index < particles.size(); ++index)
    {
        const simulation::Particle& particle = particles[index];
        const Vec3 position = particle.position;
        const double radius = particle_display_radius(particles[index].sigma);
        const Vec3 relative = position - basis.eye;
        const double depth = dot(relative, basis.forward);
        if (depth + radius < near_plane || depth - radius > far_plane)
        {
            continue;
        }

        const double horizontal = dot(relative, basis.right);
        if (std::abs(horizontal) >
            depth * horizontal_tangent +
                radius * horizontal_radius_factor)
        {
            continue;
        }

        const double vertical = dot(relative, basis.up);
        if (std::abs(vertical) >
            depth * tan_half_fov + radius * vertical_radius_factor)
        {
            continue;
        }

        const bool sphere_fully_in_front = depth - radius >= near_plane;
        const double projected_radius = sphere_fully_in_front
            ? radius * viewport_height / (2.0 * tan_half_fov * depth)
            : 0.0;
        if (sphere_fully_in_front &&
            projected_radius <= point_render_radius_pixels)
        {
            point_particle_indices.push_back(index);
            continue;
        }

        const bool selected =
            static_cast<std::uint64_t>(index + 1) == selected_molecule_id ||
            std::find(selected_particles.begin(), selected_particles.end(),
                index) != selected_particles.end();
        const int detail_override =
            sphere_fully_in_front &&
                    projected_radius <= low_detail_radius_pixels
                ? low_detail_sphere_index
                : -1;
        draw_sphere(position, radius, false, selected, particle.charge,
            particle.atomic_number, detail_override);
    }

    if (!point_particle_indices.empty())
    {
        glDisable(GL_LIGHTING);
        glPointSize(2.0F);
        glBegin(GL_POINTS);
        for (const std::size_t index : point_particle_indices)
        {
            const simulation::Particle& particle = particles[index];
            const bool selected =
                static_cast<std::uint64_t>(index + 1) ==
                    selected_molecule_id ||
                std::find(selected_particles.begin(), selected_particles.end(),
                    index) != selected_particles.end();
            const COLORREF color = selected
                ? x_axis_color
                : particle.charge > 0.0
                    ? RGB(225, 132, 110)
                    : particle.charge < 0.0
                        ? RGB(151, 154, 232)
                        : element_color(particle.atomic_number);
            glColor3ub(GetRValue(color), GetGValue(color), GetBValue(color));
            glVertex3d(particle.position.x, particle.position.y,
                particle.position.z);
        }
        glEnd();
        glPointSize(1.0F);
    }

    Vec3 preview_position{};
    const double preview_z = simulation_engine.config().two_dimensional
        ? 0.0 : molecule_placement_height;
    if (molecule_tool_active && pointer_over_scene &&
        screen_to_plane(client_area, pointer_position,
            preview_z, preview_position))
    {
        draw_sphere(
            Vec3{preview_position.x, preview_position.y, preview_z},
            element_display_radius(selected_element_number), true, false,
            0.0, selected_element_number);
    }
}

void draw_square_lattice_preview()
{
    if (!square_lattice_dragging)
    {
        return;
    }
    glDisable(GL_LIGHTING);
    glLineWidth(2.0F);
    glColor3ub(GetRValue(x_axis_color), GetGValue(x_axis_color),
        GetBValue(x_axis_color));
    const double dx = square_lattice_end.x - square_lattice_start.x;
    const double dy = square_lattice_end.y - square_lattice_start.y;
    const double side = (std::max)(std::abs(dx), std::abs(dy));
    const double direction_x = dx < 0.0 ? -1.0 : 1.0;
    const double direction_y = dy < 0.0 ? -1.0 : 1.0;
    const double end_x = square_lattice_start.x + direction_x * side;
    const double end_y = square_lattice_start.y + direction_y * side;
    glBegin(GL_LINE_LOOP);
    glVertex3d(square_lattice_start.x, square_lattice_start.y,
        square_lattice_start.z);
    glVertex3d(end_x, square_lattice_start.y,
        square_lattice_start.z);
    glVertex3d(end_x, end_y,
        square_lattice_start.z);
    glVertex3d(square_lattice_start.x, end_y,
        square_lattice_start.z);
    glEnd();

    const std::size_t columns = static_cast<std::size_t>(
        std::ceil(std::sqrt(static_cast<double>(square_lattice_count))));
    const std::size_t rows =
        (square_lattice_count + columns - 1) / columns;
    const double spacing = side /
        static_cast<double>((std::max)(columns, rows));
    const double center_x = (square_lattice_start.x + end_x) * 0.5;
    const double center_y = (square_lattice_start.y + end_y) * 0.5;
    const double start_x = center_x -
        spacing * static_cast<double>(columns - 1) * 0.5;
    const double start_y = center_y -
        spacing * static_cast<double>(rows - 1) * 0.5;
    glPointSize(5.0F);
    glBegin(GL_POINTS);
    for (std::size_t index = 0; index < square_lattice_count; ++index)
    {
        const std::size_t column = index % columns;
        const std::size_t row = index / columns;
        glVertex3d(start_x + static_cast<double>(column) * spacing,
            start_y + static_cast<double>(row) * spacing,
            square_lattice_start.z);
    }
    glEnd();
    glPointSize(1.0F);
    glLineWidth(1.0F);
}

void draw_bonds()
{
    glDisable(GL_LIGHTING);
    glLineWidth(2.0F);
    glColor3ub(GetRValue(z_axis_color), GetGValue(z_axis_color),
        GetBValue(z_axis_color));
    glBegin(GL_LINES);
    const auto& particles = simulation_engine.particles();
    for (const simulation::Bond& bond : simulation_engine.bonds())
    {
        if (bond.first >= particles.size() || bond.second >= particles.size())
        {
            continue;
        }
        const Vec3 first = particles[bond.first].position;
        const Vec3 second = particles[bond.second].position;
        glVertex3d(first.x, first.y, first.z);
        glVertex3d(second.x, second.y, second.z);
    }
    glEnd();
    glLineWidth(1.0F);
}

void draw_interaction_force()
{
    if (!molecule_dragging && selected_particles.empty() &&
        selected_molecule_id == 0)
    {
        return;
    }

    glDisable(GL_LIGHTING);
    glLineWidth(2.0F);
    glColor3ub(GetRValue(z_axis_color), GetGValue(z_axis_color),
        GetBValue(z_axis_color));
    if (molecule_dragging)
    {
        glBegin(GL_LINES);
        if (cached_force_arrow.visible)
        {
            for (const Vec3 vertex : cached_force_arrow.vertices)
            {
                glVertex3d(vertex.x, vertex.y, vertex.z);
            }
        }
        glEnd();
        glLineWidth(1.0F);
        return;
    }

    const CameraBasis basis = camera_basis();
    glBegin(GL_LINES);
    const auto& particles = simulation_engine.particles();
    std::size_t visible_vectors = 0;
    const auto draw_particle_force = [&](std::size_t index) {
        if (index >= particles.size() ||
            visible_vectors >= maximum_visible_force_vectors)
        {
            return;
        }
        const simulation::Particle& particle = particles[index];
        const Vec3 force = particle.external_force + particle.transient_force;
        const double magnitude = std::sqrt(dot(force, force));
        if (magnitude < 1e-9)
        {
            return;
        }
        ++visible_vectors;
        const Vec3 direction = force * (1.0 / magnitude);
        const double arrow_length = (std::min)(5.0, magnitude * 0.05);
        const Vec3 endpoint = particle.position + direction * arrow_length;
        Vec3 side = normalized(cross(direction, basis.forward));
        if (dot(side, side) < 1e-12)
        {
            side = normalized(cross(direction, basis.up));
        }
        const double head_length = (std::min)(0.25, arrow_length * 0.3);
        const Vec3 head_base = endpoint - direction * head_length;
        const Vec3 wing = side * (head_length * 0.55);
        glVertex3d(particle.position.x, particle.position.y, particle.position.z);
        glVertex3d(endpoint.x, endpoint.y, endpoint.z);
        glVertex3d(endpoint.x, endpoint.y, endpoint.z);
        glVertex3d(head_base.x + wing.x, head_base.y + wing.y,
            head_base.z + wing.z);
        glVertex3d(endpoint.x, endpoint.y, endpoint.z);
        glVertex3d(head_base.x - wing.x, head_base.y - wing.y,
            head_base.z - wing.z);
    };

    if (molecule_dragging)
    {
        draw_particle_force(interacting_particle);
    }
    if (selected_particles.empty())
    {
        if (selected_molecule_id > 0 &&
            (!molecule_dragging ||
                selected_molecule_id != interacting_particle + 1))
        {
            draw_particle_force(
                static_cast<std::size_t>(selected_molecule_id - 1));
        }
    }
    else
    {
        for (const std::size_t index : selected_particles)
        {
            if (molecule_dragging && index == interacting_particle)
            {
                continue;
            }
            draw_particle_force(index);
            if (visible_vectors >= maximum_visible_force_vectors)
            {
                break;
            }
        }
    }
    glEnd();
    glLineWidth(1.0F);
}

void render_scene(const RECT& client_area)
{
    const RECT area = scene_area(client_area);
    const int width = scene_width(client_area);
    const int height = (std::max)(1, static_cast<int>(client_area.bottom));

    glDrawBuffer(GL_BACK);
    glViewport(0, 0, width, height);
    glEnable(GL_SCISSOR_TEST);
    glScissor(area.left, height - area.bottom,
        area.right - area.left, area.bottom - area.top);
    glClearColor(GetRValue(canvas_color) / 255.0F,
        GetGValue(canvas_color) / 255.0F,
        GetBValue(canvas_color) / 255.0F, 1.0F);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    set_camera_viewport(client_area);
    set_camera_matrices(client_area);

    const GLfloat ambient[]{0.23F, 0.25F, 0.29F, 1.0F};
    const GLfloat diffuse[]{0.85F, 0.91F, 1.0F, 1.0F};
    const GLfloat light_position[]{-12.0F, -10.0F, 24.0F, 1.0F};
    glLightfv(GL_LIGHT0, GL_AMBIENT, ambient);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, diffuse);
    glLightfv(GL_LIGHT0, GL_POSITION, light_position);
    glEnable(GL_LIGHT0);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glEnable(GL_COLOR_MATERIAL);
    glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
    glEnable(GL_NORMALIZE);
    if (graphics_quality == GraphicsQuality::performance)
    {
        glDisable(GL_LINE_SMOOTH);
    }
    else
    {
        glEnable(GL_LINE_SMOOTH);
        glHint(GL_LINE_SMOOTH_HINT,
            graphics_quality == GraphicsQuality::quality
                ? GL_NICEST : GL_DONT_CARE);
    }

    draw_grid();
    draw_simulation_boundaries();
    draw_walls();
    draw_bonds();
    draw_molecules(client_area);
    draw_particle_trails();
    draw_square_lattice_preview();
    draw_interaction_force();

    glDisable(GL_LIGHTING);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
}

void draw_toolbar(HDC device_context, const RECT& client_area, HFONT title_font,
    HFONT small_font, HFONT status_font)
{
    const RECT toolbar = toolbar_area(client_area);
    fill_rectangle(device_context, toolbar, toolbar_color);
    draw_line(device_context, client_area.left, toolbar.bottom - 1,
        client_area.right, toolbar.bottom - 1, border_color);

    const int brand_center_y = toolbar.top + toolbar_height / 2;
    draw_filled_circle(device_context, workspace_rail_width / 2,
        brand_center_y, 8, active_surface_color, x_axis_color);
    RECT title_area{toolbar.left + 74, toolbar.top + 13,
        toolbar.left + 226, toolbar.top + 37};
    draw_text(device_context, L"BONDERIUM", title_area,
        primary_text_color, title_font);
    RECT subtitle_area{toolbar.left + 75, toolbar.top + 40,
        toolbar.left + 226, toolbar.top + 58};
    draw_text(device_context,
        simulation_engine.config().two_dimensional
            ? L"2D SIMULATION" : L"3D SIMULATION",
        subtitle_area, muted_text_color, small_font);

    const RECT molecule_button = molecule_tool_area(client_area);
    const bool molecule_hovered = pointer_over_button(molecule_button);
    fill_rectangle(device_context, molecule_button,
        molecule_tool_active ? active_surface_color
            : molecule_hovered ? hovered_button_color(surface_color)
                               : surface_color);
    draw_button_chrome(device_context, molecule_button,
        molecule_tool_active, molecule_hovered);
    draw_button_ripple(device_context, molecule_button);
    draw_text(device_context,
        molecule_tool_active
            ? localized_text(L"ОТМЕНА", L"CANCEL")
            : localized_text(L"+  АТОМ", L"+  ATOM"),
        RECT{molecule_button.left + 6, molecule_button.top + 2,
            molecule_button.right - 6, molecule_button.bottom - 2},
        molecule_tool_active ? x_axis_color : primary_text_color,
        button_font, DT_CENTER | DT_VCENTER);

    const RECT simulation_button = simulation_tool_area(client_area);
    const bool simulation_hovered = pointer_over_button(simulation_button);
    fill_rectangle(device_context, simulation_button,
        simulation_running ? active_surface_color
            : simulation_hovered ? hovered_button_color(surface_color)
                                 : surface_color);
    draw_button_chrome(device_context, simulation_button,
        simulation_running, simulation_hovered);
    draw_button_ripple(device_context, simulation_button);
    draw_text(device_context,
        simulation_running
            ? localized_text(L"Ⅱ  ПАУЗА", L"Ⅱ  PAUSE")
            : localized_text(L"▶  ПУСК", L"▶  RUN"),
        RECT{simulation_button.left + 6, simulation_button.top + 2,
            simulation_button.right - 6, simulation_button.bottom - 2},
        simulation_running ? x_axis_color : primary_text_color,
        button_font, DT_CENTER | DT_VCENTER);

    const RECT time_slider = time_flow_slider_area(client_area);
    wchar_t time_flow_label[24]{};
    std::swprintf(time_flow_label,
        sizeof(time_flow_label) / sizeof(time_flow_label[0]),
        localized_text(L"ВРЕМЯ  %.2fx", L"TIME  %.2fx"),
        time_flow_factor);
    draw_text(device_context, time_flow_label,
        RECT{time_slider.left, time_slider.top,
            time_slider.right, time_slider.top + 19},
        muted_text_color, small_font, DT_CENTER);
    const int slider_left = time_slider.left + 8;
    const int slider_right = time_slider.right - 8;
    const int slider_y = time_slider.top + 31;
    draw_line(device_context, slider_left, slider_y, slider_right,
        slider_y, border_color, 3);
    const double normalized_speed =
        (time_flow_factor - minimum_time_flow_factor) /
        (maximum_time_flow_factor - minimum_time_flow_factor);
    const int slider_x = slider_left + static_cast<int>(
        normalized_speed * (slider_right - slider_left));
    draw_line(device_context, slider_left, slider_y, slider_x,
        slider_y, x_axis_color, 3);
    draw_filled_circle(device_context, slider_x, slider_y, 5,
        primary_text_color, x_axis_color);

    const RECT save_button = save_project_tool_area(client_area);
    const int state_left = time_slider.right + 28;
    const int state_right = (std::max)(state_left,
        static_cast<int>(save_button.left) - 10);
    if (state_right - state_left >= 48)
    {
        const COLORREF state_color =
            simulation_running ? x_axis_color : muted_text_color;
        draw_filled_circle(device_context, time_slider.right + 18,
            toolbar.top + 41, 4, state_color, state_color);
        draw_text(device_context,
            simulation_running
                ? localized_text(L"ЗАПУЩЕНО", L"RUNNING")
                : localized_text(L"ПАУЗА", L"PAUSED"),
            RECT{state_left, toolbar.top + 28, state_right, toolbar.top + 56},
            state_color, status_font);
    }

    const bool save_hovered = pointer_over_button(save_button);
    fill_rectangle(device_context, save_button,
        save_hovered ? hovered_button_color(surface_color) : surface_color);
    draw_button_chrome(device_context, save_button, false, save_hovered);
    draw_button_ripple(device_context, save_button);
    draw_text(device_context, localized_text(L"СОХРАНИТЬ", L"SAVE"),
        RECT{save_button.left + 5, save_button.top,
            save_button.right - 5, save_button.bottom},
        primary_text_color, small_font, DT_CENTER);

    const RECT graphics_button = graphics_tool_area(client_area);
    const bool graphics_hovered = pointer_over_button(graphics_button);
    fill_rectangle(device_context, graphics_button,
        graphics_hovered
            ? hovered_button_color(surface_color) : surface_color);
    draw_button_chrome(device_context, graphics_button, false, graphics_hovered);
    draw_button_ripple(device_context, graphics_button);
    draw_icon(device_context, graphics_button, 4, primary_text_color);
}

void draw_footer(HDC device_context, const RECT& client_area, HFONT small_font,
    HFONT status_font)
{
    const RECT footer = footer_area(client_area);
    fill_rectangle(device_context, footer, footer_color);
    draw_line(device_context, footer.left, footer.top,
        footer.right, footer.top, border_color);

    wchar_t particle_value[24]{};
    wchar_t temperature_value[24]{};
    wchar_t pressure_value[24]{};
    wchar_t energy_value[24]{};
    const simulation::Metrics& metrics = simulation_engine.metrics();
    std::swprintf(particle_value, std::size(particle_value),
        L"%llu", static_cast<unsigned long long>(
            simulation_engine.particles().size()));
    std::swprintf(temperature_value,
        std::size(temperature_value), L"%.3f", metrics.temperature);
    if (metrics.pressure_available)
    {
        std::swprintf(pressure_value,
            std::size(pressure_value), L"%.3f", metrics.pressure);
    }
    else
    {
        std::swprintf(pressure_value,
            std::size(pressure_value), L"—");
    }
    std::swprintf(energy_value,
        std::size(energy_value), L"%.3f", metrics.total_energy);

    struct Metric
    {
        const wchar_t* label;
        const wchar_t* value;
        COLORREF color;
        const wchar_t* unit;
    };
    const Metric metrics_to_show[]{
        {localized_text(L"ЧАСТИЦЫ", L"PARTICLES"),
            particle_value, primary_text_color, L"atoms"},
        {localized_text(L"ТЕМПЕРАТУРА", L"TEMPERATURE"),
            temperature_value, x_axis_color, L"kT"},
        {localized_text(L"ДАВЛЕНИЕ", L"PRESSURE"),
            metrics.pressure_available ? pressure_value : L"—",
            primary_text_color, L"ε/σ³"},
        {localized_text(L"ПОЛНАЯ ЭНЕРГИЯ", L"TOTAL ENERGY"),
            energy_value, primary_text_color, L"ε"}};
    const int width = (std::max)(1,
        static_cast<int>(footer.right - footer.left));
    const int column_width = width / static_cast<int>(
        std::size(metrics_to_show));
    for (int index = 0; index < static_cast<int>(
            std::size(metrics_to_show)); ++index)
    {
        const int left = footer.left + index * column_width;
        const int right = index == 3 ? footer.right : left + column_width;
        draw_text(device_context, metrics_to_show[index].label,
            RECT{left + 18, footer.top + 19, right - 12, footer.top + 39},
            muted_text_color, small_font);
        draw_text(device_context, metrics_to_show[index].value,
            RECT{left + 18, footer.top + 44, right - 56, footer.top + 78},
            metrics_to_show[index].color, status_font);
        draw_text(device_context, metrics_to_show[index].unit,
            RECT{right - 54, footer.top + 55, right - 10, footer.top + 75},
            muted_text_color, small_font, DT_LEFT);
        if (index > 0)
        {
            draw_line(device_context, left, footer.top + 16,
                left, footer.bottom - 16, border_color);
        }
    }
}

void draw_status_bar(HDC device_context, const RECT& client_area)
{
    const RECT status = status_bar_area(client_area);
    fill_rectangle(device_context, status, toolbar_color);
    draw_line(device_context, status.left, status.top,
        status.right, status.top, border_color);
    draw_filled_circle(device_context, status.left + workspace_rail_width + 16,
        status.top + status_bar_height / 2, 3,
        simulation_running ? x_axis_color : muted_text_color,
        simulation_running ? x_axis_color : muted_text_color);
    draw_text(device_context,
        simulation_running
            ? localized_text(L"СИМУЛЯЦИЯ ЗАПУЩЕНА", L"SIMULATION RUNNING")
            : localized_text(L"СИМУЛЯЦИЯ ПРИОСТАНОВЛЕНА", L"SIMULATION PAUSED"),
        RECT{status.left + workspace_rail_width + 27, status.top + 4,
            status.left + workspace_rail_width + 230, status.bottom - 4},
        muted_text_color, small_font);
    wchar_t performance[64]{};
    std::swprintf(performance, std::size(performance),
        L"%.0f FPS  ·  %.0f STEPS/S",
        telemetry.frames_per_second, telemetry.simulation_steps_per_second);
    draw_text(device_context, performance,
        RECT{status.right - 260, status.top + 4,
            status.right - 16, status.bottom - 4},
        muted_text_color, small_font, DT_RIGHT);
}

void draw_toolbar_overlay(HDC device_context, const RECT& client_area)
{
    if (title_font != nullptr && small_font != nullptr &&
        button_font != nullptr && status_font != nullptr)
    {
        draw_toolbar(device_context, client_area, title_font, small_font,
            status_font);
    }
}

void draw_footer_overlay(HDC device_context, const RECT& client_area)
{
    if (small_font != nullptr && status_font != nullptr)
    {
        draw_footer(device_context, client_area, small_font, status_font);
    }
}

void draw_status_bar_overlay(HDC device_context, const RECT& client_area)
{
    if (small_font != nullptr)
    {
        draw_status_bar(device_context, client_area);
    }
}

void draw_tools_panel_overlay(HDC device_context, const RECT& client_area)
{
    if (!tools_panel_visible)
    {
        return;
    }
    const RECT panel = tools_panel_area(client_area);
    fill_rectangle(device_context, panel, toolbar_color);
    draw_line(device_context, panel.left, panel.top,
        panel.left, panel.bottom, border_color);
    draw_line(device_context, panel.left, panel.top + 38,
        panel.right, panel.top + 38, border_color);
    draw_text(device_context,
        workspace_page == WorkspacePage::objects
            ? localized_text(L"ИНСТРУМЕНТЫ СЦЕНЫ",
                L"SCENE TOOLS")
        : workspace_page == WorkspacePage::closed
            ? localized_text(L"ИНСТРУМЕНТЫ", L"TOOLS")
            : workspace_page_title(workspace_page),
        RECT{panel.left + 14, panel.top + 10, panel.right - 112, panel.top + 28},
        primary_text_color, button_font);
    if (workspace_page != WorkspacePage::closed)
    {
        draw_text(device_context, workspace_page_hint(workspace_page),
            RECT{panel.left + 14, panel.top + 27,
                panel.right - 112, panel.top + 39},
            muted_text_color, small_font);
    }
    if (workspace_page == WorkspacePage::objects)
    {
        wchar_t particle_count[20]{};
        std::swprintf(particle_count, std::size(particle_count), L"%llu",
            static_cast<unsigned long long>(
                simulation_engine.particles().size()));
        draw_rounded_surface(device_context,
            RECT{panel.right - 100, panel.top + 5,
                panel.right - 40, panel.top + 33},
            surface_color, border_color, 8);
        draw_text(device_context, particle_count,
            RECT{panel.right - 96, panel.top + 8,
                panel.right - 44, panel.top + 30},
            x_axis_color, small_font, DT_CENTER | DT_VCENTER);
    }
    draw_line(device_context, panel.right - 25, panel.top + 13,
        panel.right - 13, panel.top + 25, muted_text_color);
    draw_line(device_context, panel.right - 13, panel.top + 13,
        panel.right - 25, panel.top + 25, muted_text_color);

    const auto draw_tool_button = [device_context](const RECT& area,
                                      const wchar_t* label, bool active) {
        if (area.right <= area.left || area.bottom <= area.top)
        {
            return;
        }
        const bool hovered = pointer_over_button(area);
        const COLORREF background =
            active ? active_surface_color
                   : hovered ? hovered_button_color(surface_color)
                             : surface_color;
        draw_rounded_surface(device_context, area, background,
            active || hovered ? x_axis_color : border_color, 9);
        if (active)
        {
            draw_line(device_context, area.left + 2, area.top + 8,
                area.left + 2, area.bottom - 8, x_axis_color, 3);
        }
        draw_button_ripple(device_context, area);
        draw_text(device_context, label,
            RECT{area.left + 7, area.top + 2,
                area.right - 7, area.bottom - 2},
            active ? x_axis_color : primary_text_color,
            small_font, DT_CENTER | DT_VCENTER | DT_WORDBREAK);
    };
    const wchar_t* style_names[]{
        localized_text(L"ГЛУБОКИЙ КОСМОС", L"DEEP SPACE"),
        localized_text(L"АРКТИКА", L"ARCTIC"),
        localized_text(L"ЛЕС", L"FOREST"),
        localized_text(L"ЯНТАРЬ", L"AMBER"),
        localized_text(L"ОРХИДЕЯ", L"ORCHID")};
    if (workspace_page == WorkspacePage::thermodynamics)
    {
        const auto& metrics = simulation_engine.metrics();
        wchar_t values[7][32]{};
        std::swprintf(values[0], std::size(values[0]), L"%llu",
            static_cast<unsigned long long>(
                simulation_engine.particles().size()));
        std::swprintf(values[1], std::size(values[1]), L"%.4f",
            metrics.temperature);
        std::swprintf(values[2], std::size(values[2]), L"%.4f",
            metrics.kinetic_energy);
        std::swprintf(values[3], std::size(values[3]), L"%.4f",
            metrics.potential_energy);
        std::swprintf(values[4], std::size(values[4]), L"%.4f",
            metrics.total_energy);
        std::swprintf(values[5], std::size(values[5]), L"%.4f",
            metrics.pressure);
        std::swprintf(values[6], std::size(values[6]), L"%.4f",
            metrics.number_density);
        const wchar_t* labels[]{
            localized_text(L"МОЛЕКУЛЫ", L"PARTICLES"),
            localized_text(L"ТЕМПЕРАТУРА", L"TEMPERATURE"),
            localized_text(L"КИНЕТИЧЕСКАЯ ЭНЕРГИЯ", L"KINETIC ENERGY"),
            localized_text(L"ПОТЕНЦИАЛЬНАЯ ЭНЕРГИЯ", L"POTENTIAL ENERGY"),
            localized_text(L"ПОЛНАЯ ЭНЕРГИЯ", L"TOTAL ENERGY"),
            localized_text(L"ДАВЛЕНИЕ", L"PRESSURE"),
            localized_text(L"ПЛОТНОСТЬ", L"DENSITY")};
        for (int index = 0; index < 7; ++index)
        {
            const int top = panel.top + 52 + index * 48;
            draw_text(device_context, labels[index],
                RECT{panel.left + 14, top, panel.right - 14, top + 16},
                muted_text_color, small_font);
            draw_text(device_context,
                index >= 5 && !metrics.pressure_available
                    ? L"—" : values[index],
                RECT{panel.left + 14, top + 15,
                    panel.right - 14, top + 39},
                index == 1 ? x_axis_color : primary_text_color,
                status_font);
            if (index < 6)
            {
                draw_line(device_context, panel.left + 12, top + 44,
                    panel.right - 12, top + 44, border_color);
            }
        }
        draw_tool_button(tools_panel_button_area(client_area, 0),
            localized_text(L"ГРАФИКИ И ЗАПИСЬ", L"CHARTS AND RECORDING"),
            false);
        draw_tool_button(tools_panel_button_area(client_area, 1),
            localized_text(L"ФИЗИЧЕСКИЙ КАЛЬКУЛЯТОР",
                L"PHYSICS CALCULATOR"), false);
        return;
    }
    if (workspace_page == WorkspacePage::model_info)
    {
        draw_icon(device_context,
            RECT{panel.left + 75, panel.top + 78,
                panel.right - 75, panel.top + 128}, 3, x_axis_color);
        draw_text(device_context,
            localized_text(L"КЛАССИЧЕСКАЯ МОДЕЛЬ", L"CLASSICAL MODEL"),
            RECT{panel.left + 12, panel.top + 146,
                panel.right - 12, panel.top + 170},
            primary_text_color, button_font, DT_CENTER);
        draw_text(device_context,
            localized_text(
                L"Безразмерная классическая динамика. Электронная структура, "
                L"химические реакции и квантовые эффекты не моделируются. "
                L"Параметры элементов эвристические.",
                L"Dimensionless classical dynamics. Electronic structure, "
                L"chemical reactions, and quantum effects are not modeled. "
                L"Element parameters are heuristic."),
            RECT{panel.left + 16, panel.top + 184,
                panel.right - 16, panel.top + 254},
            muted_text_color, small_font, DT_CENTER | DT_WORDBREAK);
        return;
    }
    if (workspace_page == WorkspacePage::dynamics)
    {
        const wchar_t* labels[]{
            localized_text(L"ИНСТРУМЕНТ ВЗАИМОДЕЙСТВИЯ", L"INTERACTION TOOL"),
            localized_text(L"ТЕРМОСТАТ", L"THERMOSTAT"),
            localized_text(L"ИНТЕГРАТОР", L"INTEGRATOR"),
            localized_text(L"КУЛОНОВСКИЙ РЕШАТЕЛЬ", L"COULOMB SOLVER"),
            localized_text(L"ГРАНИЦЫ", L"BOUNDARIES"),
            localized_text(L"ГРАВИТАЦИЯ", L"GRAVITY"),
            localized_text(L"ГРАФИКИ И ЗАПИСЬ", L"CHARTS AND RECORDING")};
        const wchar_t* values[]{
            interaction_tool == InteractionTool::select
                ? localized_text(L"ВЫБОР", L"SELECT")
                : interaction_tool == InteractionTool::spring_drag
                ? localized_text(L"ПРУЖИНА", L"SPRING")
                : localized_text(L"СИЛА", L"FORCE"),
            simulation_engine.config().thermostat == simulation::Thermostat::none
                ? localized_text(L"ВЫКЛ", L"OFF")
                : localized_text(L"ВКЛ", L"ON"),
            simulation_engine.config().integrator ==
                    simulation::Integrator::velocity_verlet
                ? L"VELOCITY VERLET" : L"KICK-DRIFT-KICK",
            simulation_engine.config().coulomb_solver ==
                    simulation::CoulombSolver::barnes_hut
                ? L"BARNES-HUT" : L"ПРЯМОЙ",
            simulation_engine.config().boundary_mode ==
                    simulation::BoundaryMode::none
                ? localized_text(L"ВЫКЛ", L"OFF")
                : localized_text(L"ВКЛ", L"ON"),
            simulation_engine.config().gravity_z == 0.0
                ? localized_text(L"ВЫКЛ", L"OFF")
                : localized_text(L"ВКЛ", L"ON"),
            localized_text(L"ОТКРЫТЬ", L"OPEN")};
        for (int index = 0; index < 7; ++index)
        {
            const RECT button = tools_panel_button_area(client_area, index);
            draw_tool_button(button, labels[index], false);
            draw_text(device_context, values[index],
                RECT{button.left + 8, button.top + 13,
                    button.right - 8, button.bottom},
                x_axis_color, small_font, DT_RIGHT);
        }
        wchar_t speed_label[32]{};
        std::swprintf(speed_label, std::size(speed_label),
            localized_text(L"Скорость времени: %.2fx",
                L"Time speed: %.2fx"), time_flow_factor);
        draw_text(device_context, speed_label,
            RECT{panel.left + 14, panel.top + 342,
                panel.right - 14, panel.top + 368},
            muted_text_color, small_font);
        return;
    }
    if (workspace_page == WorkspacePage::settings)
    {
        for (int index = 0; index < 5; ++index)
        {
            draw_tool_button(tools_panel_button_area(client_area, index),
                style_names[index],
                static_cast<int>(visual_style) == index);
        }
        const wchar_t* settings_labels[]{
            localized_text(L"КАЧЕСТВО ГРАФИКИ", L"GRAPHICS QUALITY"),
            localized_text(L"СЕТКА", L"GRID"),
            localized_text(L"ОКНО ГРАФИКОВ", L"CHART WINDOW"),
            localized_text(L"ДОП. НАСТРОЙКИ", L"MORE SETTINGS"),
            localized_text(L"АВТОНАСТРОЙКА ПК", L"AUTO CONFIGURE PC"),
            localized_text(L"ПЕРЕЗАПУСК", L"RESTART"),
            localized_text(L"ЯЗЫК: РУССКИЙ", L"LANGUAGE: ENGLISH")};
        for (int index = 0; index < 6; ++index)
        {
            draw_tool_button(tools_panel_button_area(client_area, index + 5),
                settings_labels[index], false);
        }
        draw_tool_button(tools_panel_button_area(client_area, 11),
            settings_labels[6], false);
        return;
    }
    if (workspace_page == WorkspacePage::experiments)
    {
        const wchar_t* labels[]{
            localized_text(L"ТАБЛИЦА ЭЛЕМЕНТОВ", L"PERIODIC TABLE"),
            localized_text(L"НАЗНАЧИТЬ ЭЛЕМЕНТ ГРУППЕ", L"SET GROUP ELEMENT"),
            localized_text(L"ПАРАМЕТРЫ ГРУППЫ", L"GROUP PARAMETERS"),
            localized_text(L"ТЕПЛОВОЙ ИМПУЛЬС", L"THERMAL VELOCITIES"),
            localized_text(L"СБРОСИТЬ СКОРОСТИ", L"RESET VELOCITIES"),
            localized_text(L"СМЕНИТЬ ЗНАК ЗАРЯДА", L"INVERT CHARGES"),
            localized_text(L"ОБРАЗЕЦ ГАЗА · 64", L"GAS SAMPLE · 64"),
            localized_text(L"ИОННАЯ ПАРА", L"ION PAIR"),
            localized_text(L"МОЛЕКУЛА ВОДЫ · H₂O", L"WATER MOLECULE · H₂O"),
            localized_text(L"КРИСТАЛЛ · NaCl", L"CRYSTAL · NaCl"),
            particle_trails.enabled()
                ? localized_text(L"СЛЕД ЧАСТИЦЫ: ВКЛ",
                    L"PARTICLE TRAIL: ON")
                : localized_text(L"СЛЕД ЧАСТИЦЫ: ВЫКЛ",
                    L"PARTICLE TRAIL: OFF")};
        const elements::Element* element =
            elements::find(selected_element_number);
        for (int index = 0; index < 11; ++index)
        {
            const RECT button = tools_panel_button_area(client_area, index);
            draw_tool_button(button, labels[index], false);
        }
        if (element != nullptr)
        {
            wchar_t element_label[96]{};
            std::swprintf(element_label, std::size(element_label),
                localized_text(L"АКТИВНЫЙ ЭЛЕМЕНТ: %s · Z=%d",
                    L"ACTIVE ELEMENT: %s · Z=%d"),
                english_language
                    ? elements::english_name(element->atomic_number)
                    : element->symbol,
                element->atomic_number);
            draw_text(device_context, element_label,
                RECT{panel.left + 12, panel.top + 446,
                    panel.right - 12, panel.top + 468},
                element_color(element->atomic_number), small_font);
            wchar_t model_label[96]{};
            std::swprintf(model_label, std::size(model_label),
                localized_text(L"Масса %.3g а.е.м. · радиус %.0f пм",
                    L"Mass %.3g amu · radius %.0f pm"),
                element->atomic_mass, element->covalent_radius_pm);
            draw_text(device_context, model_label,
                RECT{panel.left + 12, panel.top + 470,
                    panel.right - 12, panel.top + 492},
                muted_text_color, small_font);
        }
        return;
    }
    const int card_top = panel.top + 52;
    const RECT group_areas[]{
        RECT{panel.left + 10, card_top,
            panel.right - 10, card_top + 102},
        RECT{panel.left + 10, card_top + 112,
            panel.right - 10, card_top + 256},
        RECT{panel.left + 10, card_top + 266,
            panel.right - 10, card_top + 374},
        RECT{panel.left + 10, card_top + 384,
            panel.right - 10, card_top + 492},
        RECT{panel.left + 10, card_top + 502,
            panel.right - 10, card_top + 570}};
    const wchar_t* group_titles[]{
        localized_text(L"СОЗДАНИЕ", L"CREATION"),
        localized_text(L"ВЫБОР И ДЕЙСТВИЕ", L"SELECTION & ACTION"),
        localized_text(L"ЭКСПЕРИМЕНТ", L"EXPERIMENT"),
        localized_text(L"ПАРАМЕТРЫ МОДЕЛИ", L"MODEL PARAMETERS"),
        localized_text(L"ОПЕРАЦИИ", L"OPERATIONS")};
    for (int group = 0; group < static_cast<int>(std::size(group_areas)); ++group)
    {
        const RECT area = group_areas[group];
        draw_rounded_surface(device_context, area, surface_color,
            border_color, 14);
        draw_text(device_context, group_titles[group],
            RECT{area.left + 12, area.top + 6,
                area.right - 12, area.top + 23},
            primary_text_color, button_font);
    }
    bool has_tool_selection = false;
    bool selection_is_frozen = true;
    const auto& particles = simulation_engine.particles();
    if (selected_particles.empty())
    {
        if (selected_molecule_id > 0 &&
            selected_molecule_id <= particles.size())
        {
            has_tool_selection = true;
            selection_is_frozen =
                particles[static_cast<std::size_t>(selected_molecule_id - 1)]
                    .fixed;
        }
    }
    else
    {
        for (const std::size_t index : selected_particles)
        {
            if (index < particles.size())
            {
                has_tool_selection = true;
                selection_is_frozen =
                    selection_is_frozen && particles[index].fixed;
            }
        }
    }
    const elements::Element* create_element =
        elements::find(selected_element_number);
    wchar_t create_molecule_label[64]{};
    std::swprintf(create_molecule_label, std::size(create_molecule_label),
        localized_text(L"СОЗДАТЬ АТОМ: %s", L"CREATE ATOM: %s"),
        create_element == nullptr ? L"?" : create_element->symbol);
    draw_tool_button(tools_panel_button_area(client_area, 0),
        molecule_tool_active
            ? localized_text(L"ОТМЕНИТЬ РАЗМЕЩЕНИЕ", L"CANCEL PLACEMENT")
            : create_molecule_label,
        molecule_tool_active);
    draw_tool_button(tools_panel_button_area(client_area, 1),
        bond_tool_active
            ? localized_text(L"СОЗДАНИЕ СВЯЗИ: ВКЛ", L"BOND MODE: ON")
            : localized_text(L"СОЗДАТЬ СВЯЗЬ", L"CREATE BOND"),
        bond_tool_active);
    draw_tool_button(tools_panel_button_area(client_area, 2),
        localized_text(L"ВЫБОР / ПРУЖИНА / СИЛА",
            L"SELECT / SPRING / FORCE"), molecule_dragging);
    draw_tool_button(tools_panel_button_area(client_area, 3),
        has_tool_selection && selection_is_frozen
            ? localized_text(L"РАЗМОРОЗИТЬ ВЫБРАННЫЕ",
                L"UNFREEZE SELECTED")
            : localized_text(L"ЗАМОРОЗИТЬ ВЫБРАННЫЕ", L"FREEZE SELECTED"),
        has_tool_selection && selection_is_frozen);
    draw_tool_button(tools_panel_button_area(client_area, 4),
        molecular_tool == MolecularTool::multi_select
            ? localized_text(L"ВЫБОР ГРУППЫ: ВКЛ", L"GROUP SELECT: ON")
            : localized_text(L"ВЫБОР НЕСКОЛЬКИХ", L"MULTI-SELECT"),
        molecular_tool == MolecularTool::multi_select);
    wchar_t lattice_label[48]{};
    std::swprintf(lattice_label,
        sizeof(lattice_label) / sizeof(lattice_label[0]),
        localized_text(L"КВАДРАТНАЯ РЕШЁТКА (%llu)",
            L"SQUARE LATTICE (%llu)"),
        static_cast<unsigned long long>(square_lattice_count));
    draw_tool_button(tools_panel_button_area(client_area, 5),
        lattice_label, molecular_tool == MolecularTool::square_lattice);
    draw_tool_button(tools_panel_button_area(client_area, 6),
        localized_text(L"СЦЕНАРИЙ: ДОБАВИТЬ ШАГ", L"SCENARIO: ADD STEP"),
        false);
    draw_tool_button(tools_panel_button_area(client_area, 7),
        scenario_running
            ? localized_text(L"ОСТАНОВИТЬ СЦЕНАРИЙ", L"STOP SCENARIO")
            : localized_text(L"ЗАПУСТИТЬ СЦЕНАРИЙ", L"RUN SCENARIO"),
        scenario_running);
    draw_tool_button(tools_panel_button_area(client_area, 8),
        localized_text(L"ОЧИСТИТЬ СЦЕНАРИЙ", L"CLEAR SCENARIO"), false);
    draw_tool_button(tools_panel_button_area(client_area, 9),
        wall_tool_active
            ? localized_text(L"СТЕНА: ПРОТЯНИТЕ", L"WALL: DRAG")
            : simulation_engine.config().two_dimensional
            ? localized_text(L"СТЕНА: ЛИНИЯ 2D", L"WALL: 2D LINE")
            : localized_text(L"СТЕНА: ПЛОСКОСТЬ 3D", L"WALL: 3D PLANE"),
        wall_tool_active);
    draw_tool_button(tools_panel_button_area(client_area, 10),
        simulation_engine.config().two_dimensional
            ? localized_text(L"РАЗМЕРНОСТЬ: 2D → 3D",
                L"DIMENSIONS: 2D → 3D")
            : localized_text(L"РАЗМЕРНОСТЬ: 3D → 2D",
                L"DIMENSIONS: 3D → 2D"),
        simulation_engine.config().two_dimensional);
    const elements::Element* active_element =
        elements::find(selected_element_number);
    if (active_element != nullptr)
    {
        wchar_t element_button[64]{};
        std::swprintf(element_button, std::size(element_button),
            localized_text(L"ТАБЛИЦА ЭЛЕМЕНТОВ · %s",
                L"PERIODIC TABLE · %s"),
            english_language
                ? elements::english_name(active_element->atomic_number)
                : active_element->symbol);
        draw_tool_button(tools_panel_button_area(client_area, 11),
            element_button, false);
    }
    draw_tool_button(tools_panel_button_area(client_area, 12),
        molecular_tool == MolecularTool::lasso_select
            ? localized_text(L"ЛАССО: ОБВЕДИТЕ АТОМЫ", L"LASSO: SELECT ATOMS")
            : localized_text(L"ВЫДЕЛЕНИЕ ЛАССО", L"LASSO SELECT"),
        molecular_tool == MolecularTool::lasso_select);
    draw_tool_button(tools_panel_button_area(client_area, 13),
        localized_text(L"УДАЛЕНИЕ ОБЪЕКТОВ…", L"DELETE OBJECTS…"), false);
    draw_tool_button(tools_panel_button_area(client_area, 14),
        localized_text(L"ДОБАВИТЬ ПОСТОЯННУЮ СИЛУ",
            L"ADD CONSTANT FORCE"), false);
    draw_tool_button(tools_panel_button_area(client_area, 15),
        localized_text(L"СНЯТЬ ПОСТОЯННУЮ СИЛУ",
            L"CLEAR CONSTANT FORCE"), false);
    draw_tool_button(tools_panel_button_area(client_area, 16),
        localized_text(L"ОТМЕНИТЬ · Ctrl+Z", L"UNDO · Ctrl+Z"),
        false);

    wchar_t selection_label[48]{};
    std::swprintf(selection_label,
        sizeof(selection_label) / sizeof(selection_label[0]),
        localized_text(L"ВЫБРАНО: %llu", L"SELECTED: %llu"),
        static_cast<unsigned long long>(selected_particles.empty() &&
                selected_molecule_id != 0 ? 1 : selected_particles.size()));
    draw_text(device_context, selection_label,
        RECT{panel.left + 12, panel.top + 642,
            panel.right - 12, panel.top + 660},
        muted_text_color, small_font);
    if (!scenario_steps.empty())
    {
        wchar_t scenario_label[48]{};
        std::swprintf(scenario_label,
            sizeof(scenario_label) / sizeof(scenario_label[0]),
            localized_text(L"ШАГОВ СЦЕНАРИЯ: %llu", L"SCENARIO STEPS: %llu"),
            static_cast<unsigned long long>(scenario_steps.size()));
        draw_text(device_context, scenario_label,
            RECT{panel.left + 12, panel.top + 662,
                panel.right - 12, panel.top + 680},
            muted_text_color, small_font);
    }
}

void draw_button_help(HDC device_context, const RECT& client_area)
{
    if (!button_help_visible || button_help_text.empty() ||
        status_font == nullptr)
    {
        return;
    }

    const RECT box = button_help_bounds(client_area, button_help_anchor);
    HBRUSH brush = CreateSolidBrush(surface_color);
    if (brush == nullptr)
    {
        return;
    }
    HGDIOBJ previous_brush = SelectObject(device_context, brush);
    RECT background = box;
    FillRect(device_context, &background, brush);
    SelectObject(device_context, previous_brush);
    DeleteObject(brush);

    draw_line(device_context, box.left, box.top,
        box.right, box.top, border_color);
    draw_line(device_context, box.left, box.bottom - 1,
        box.right, box.bottom - 1, border_color);
    draw_line(device_context, box.left, box.top,
        box.left, box.bottom, border_color);
    draw_line(device_context, box.right - 1, box.top,
        box.right - 1, box.bottom, border_color);
    draw_text(device_context, button_help_text.c_str(),
        RECT{box.left + 8, box.top + 6, box.right - 8, box.bottom - 6},
        muted_text_color, status_font, DT_WORDBREAK);
}

RECT empty_scene_action_area(const RECT& client_area)
{
    const RECT scene = scene_area(client_area);
    constexpr int width = 190;
    constexpr int height = 34;
    const int left = scene.left + (scene.right - scene.left - width) / 2;
    const int top = scene.top + (scene.bottom - scene.top) / 2 + 26;
    return RECT{left, top, left + width, top + height};
}

void draw_empty_scene_guidance(HDC context, const RECT& client_area)
{
    if (main_window == nullptr || small_font == nullptr)
    {
        return;
    }

    if (!simulation_engine.particles().empty())
    {
        return;
    }

    const RECT scene = scene_area(client_area);
    draw_text(context,
        localized_text(L"Сцена пуста — создайте первый атом.",
            L"The scene is empty — create your first atom."),
        RECT{scene.left + 24, scene.top + 42,
            scene.right - 24, scene.top + 72},
        muted_text_color, status_font, DT_CENTER);
    if (!tools_panel_visible)
    {
        const RECT button = empty_scene_action_area(client_area);
        const bool hovered = pointer_over_button(button);
        draw_rounded_surface(context, button,
            hovered ? hovered_button_color(surface_color) : surface_color,
            hovered ? x_axis_color : border_color, 10);
        draw_button_ripple(context, button);
        draw_text(context,
            localized_text(L"ОТКРЫТЬ ИНСТРУМЕНТЫ", L"OPEN TOOLS"),
            RECT{button.left + 6, button.top, button.right - 6, button.bottom},
            primary_text_color, small_font, DT_CENTER | DT_VCENTER);
    }
}

void draw_overlay(HDC device_context, const RECT& client_area,
    const RECT& invalid_area)
{
    const RECT scene = scene_area(client_area);
    if (lasso_dragging && lasso_points.size() > 1 &&
        rectangles_intersect(invalid_area, scene))
    {
        HPEN lasso_pen = CreatePen(PS_SOLID, 2, x_axis_color);
        if (lasso_pen != nullptr)
        {
            HGDIOBJ previous_pen = SelectObject(device_context, lasso_pen);
            Polyline(device_context, lasso_points.data(),
                static_cast<int>(lasso_points.size()));
            MoveToEx(device_context, lasso_points.back().x,
                lasso_points.back().y, nullptr);
            LineTo(device_context, lasso_points.front().x,
                lasso_points.front().y);
            SelectObject(device_context, previous_pen);
            DeleteObject(lasso_pen);
        }
    }
    if (fps_overlay_visible && small_font != nullptr &&
        status_font != nullptr)
    {
        const RECT fps_box{scene.right - 104, scene.top + 12,
            scene.right - 12, scene.top + 54};
        if (rectangles_intersect(invalid_area, fps_box))
        {
            fill_rectangle(device_context, fps_box, toolbar_color);
            draw_line(device_context, fps_box.left, fps_box.top,
                fps_box.right, fps_box.top, border_color);
            draw_line(device_context, fps_box.left, fps_box.bottom - 1,
                fps_box.right, fps_box.bottom - 1, border_color);
            draw_line(device_context, fps_box.left, fps_box.top,
                fps_box.left, fps_box.bottom, border_color);
            draw_line(device_context, fps_box.right - 1, fps_box.top,
                fps_box.right - 1, fps_box.bottom, border_color);
            wchar_t fps_value[24]{};
            std::swprintf(fps_value, std::size(fps_value), L"%.0f",
                telemetry.frames_per_second);
            draw_text(device_context, L"FPS",
                RECT{fps_box.left + 8, fps_box.top + 4,
                    fps_box.left + 36, fps_box.bottom - 4},
                muted_text_color, small_font);
            draw_text(device_context, fps_value,
                RECT{fps_box.left + 36, fps_box.top + 3,
                    fps_box.right - 7, fps_box.bottom - 3},
                x_axis_color, status_font, DT_RIGHT);
        }
    }
    if (separate_interface_windows)
    {
        return;
    }
    const RECT toolbar = toolbar_area(client_area);
    if (toolbar_visible &&
        rectangles_intersect(invalid_area, toolbar))
    {
        draw_toolbar_overlay(device_context, client_area);
    }
    if (small_font != nullptr)
    {
        const RECT rail{client_area.left,
            client_area.top + (toolbar_visible ? toolbar_height : 0),
            client_area.left + workspace_rail_width, client_area.bottom};
        if (rectangles_intersect(invalid_area, rail))
        {
            draw_workspace_rail(device_context, client_area);
        }
    }
    const RECT footer = footer_area(client_area);
    if (footer_visible &&
        rectangles_intersect(invalid_area, footer))
    {
        draw_footer_overlay(device_context, client_area);
    }
    const RECT tools = tools_panel_area(client_area);
    if (rectangles_intersect(invalid_area, tools))
    {
        draw_tools_panel_overlay(device_context, client_area);
    }
    const RECT status = status_bar_area(client_area);
    if (rectangles_intersect(invalid_area, status))
    {
        draw_status_bar_overlay(device_context, client_area);
    }
}

bool set_window_long_checked(HWND window, int index, LONG_PTR value);
void set_separate_interface_windows(HWND window, bool enabled);
void show_detached_settings_window(HWND owner);
void show_chart_window(HWND owner);
void show_periodic_table(HWND owner);
void show_calculator_window(HWND owner);
void show_graphics_menu(HWND window, bool force_popup = false);
void save_project_dialog(HWND owner);
void open_project_dialog(HWND owner);

void toggle_fullscreen(HWND window)
{
    if (separate_interface_windows)
    {
        MessageBoxW(window,
            L"Полноэкранный режим отключён, пока панели и инструменты "
            L"находятся в отдельном окне. Сначала объедините окна.",
            L"Bonderium", MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (!fullscreen)
    {
        windowed_placement.length = sizeof(windowed_placement);
        if (!GetWindowPlacement(window, &windowed_placement))
        {
            MessageBoxW(window, L"Unable to save the current window placement.",
                L"Bonderium", MB_OK | MB_ICONERROR);
            return;
        }
        windowed_style = GetWindowLongPtrW(window, GWL_STYLE);
        windowed_extended_style = GetWindowLongPtrW(window, GWL_EXSTYLE);
        const HMONITOR monitor =
            MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
        MONITORINFO monitor_info{};
        monitor_info.cbSize = sizeof(monitor_info);
        if (!GetMonitorInfoW(monitor, &monitor_info))
        {
            MessageBoxW(window, L"Unable to determine the display bounds.",
                L"Bonderium", MB_OK | MB_ICONERROR);
            return;
        }
        const LONG_PTR fullscreen_style =
            (windowed_style & ~static_cast<LONG_PTR>(WS_OVERLAPPEDWINDOW)) |
            WS_POPUP;
        const LONG_PTR fullscreen_extended_style =
            windowed_extended_style & ~static_cast<LONG_PTR>(WS_EX_WINDOWEDGE);
        if (!set_window_long_checked(window, GWL_STYLE, fullscreen_style) ||
            !set_window_long_checked(
                window, GWL_EXSTYLE, fullscreen_extended_style))
        {
            set_window_long_checked(window, GWL_STYLE, windowed_style);
            set_window_long_checked(
                window, GWL_EXSTYLE, windowed_extended_style);
            MessageBoxW(window, L"Unable to change the window display mode.",
                L"Bonderium", MB_OK | MB_ICONERROR);
            return;
        }
        if (!SetWindowPos(window, HWND_TOP,
                monitor_info.rcMonitor.left, monitor_info.rcMonitor.top,
                monitor_info.rcMonitor.right - monitor_info.rcMonitor.left,
                monitor_info.rcMonitor.bottom - monitor_info.rcMonitor.top,
                SWP_FRAMECHANGED | SWP_NOOWNERZORDER))
        {
            set_window_long_checked(window, GWL_STYLE, windowed_style);
            set_window_long_checked(
                window, GWL_EXSTYLE, windowed_extended_style);
            SetWindowPlacement(window, &windowed_placement);
            MessageBoxW(window, L"Unable to enter fullscreen mode.",
                L"Bonderium", MB_OK | MB_ICONERROR);
            return;
        }
        fullscreen = true;
    }
    else
    {
        if (!set_window_long_checked(window, GWL_STYLE, windowed_style) ||
            !set_window_long_checked(
                window, GWL_EXSTYLE, windowed_extended_style) ||
            !SetWindowPlacement(window, &windowed_placement) ||
            !SetWindowPos(window, nullptr, 0, 0, 0, 0,
                SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE |
                    SWP_NOZORDER | SWP_NOOWNERZORDER))
        {
            MessageBoxW(window, L"Unable to restore the windowed display.",
                L"Bonderium", MB_OK | MB_ICONERROR);
            return;
        }
        fullscreen = false;
    }

    InvalidateRect(window, nullptr, FALSE);
}

void configure_graphics_for_this_pc(HWND window)
{
    const int choice = MessageBoxW(window,
        L"Bonderium will check the processor, installed memory and display "
        L"resolution, then choose a graphics quality preset for this PC. "
        L"This only changes local rendering settings and does not send "
        L"hardware information anywhere. Continue?",
        L"Automatic PC configuration",
        MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2);
    if (choice != IDYES)
    {
        return;
    }

    SYSTEM_INFO system_info{};
    GetSystemInfo(&system_info);
    MEMORYSTATUSEX memory_status{};
    memory_status.dwLength = sizeof(memory_status);
    if (!GlobalMemoryStatusEx(&memory_status))
    {
        MessageBoxW(window, L"Unable to read the installed memory amount.",
            L"Automatic PC configuration", MB_OK | MB_ICONERROR);
        return;
    }

    const HMONITOR monitor =
        MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
    MONITORINFO monitor_info{};
    monitor_info.cbSize = sizeof(monitor_info);
    if (!GetMonitorInfoW(monitor, &monitor_info))
    {
        MessageBoxW(window, L"Unable to read the display resolution.",
            L"Automatic PC configuration", MB_OK | MB_ICONERROR);
        return;
    }

    const unsigned long long memory_gigabytes =
        memory_status.ullTotalPhys / (1024ULL * 1024ULL * 1024ULL);
    const int display_width =
        monitor_info.rcMonitor.right - monitor_info.rcMonitor.left;
    const int display_height =
        monitor_info.rcMonitor.bottom - monitor_info.rcMonitor.top;
    if (system_info.dwNumberOfProcessors <= 2 || memory_gigabytes < 6 ||
        display_width < 1280 || display_height < 720)
    {
        graphics_quality = GraphicsQuality::performance;
    }
    else if (system_info.dwNumberOfProcessors >= 8 &&
        memory_gigabytes >= 16 && display_width >= 1920 &&
        display_height >= 1080)
    {
        graphics_quality = GraphicsQuality::quality;
    }
    else
    {
        graphics_quality = GraphicsQuality::balanced;
    }

    InvalidateRect(window, nullptr, FALSE);
}

bool update_process_memory_usage()
{
    PROCESS_MEMORY_COUNTERS_EX counters{};
    counters.cb = sizeof(counters);
    if (!GetProcessMemoryInfo(GetCurrentProcess(),
            reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),
            sizeof(counters)))
    {
        process_memory_available = false;
        return false;
    }

    process_private_bytes =
        static_cast<std::uint64_t>(counters.PrivateUsage);
    process_memory_available = true;
    return true;
}

bool ram_budget_allows_molecule(HWND window, std::size_t additional_count = 1)
{
    if (ram_budget_bytes == 0)
    {
        return true;
    }
    if (!update_process_memory_usage())
    {
        MessageBoxW(window,
            L"Unable to measure memory usage. The requested particles were "
            L"not added "
            L"because a RAM budget is active.",
            L"Memory budget", MB_OK | MB_ICONERROR);
        return false;
    }

    const std::size_t particle_count =
        simulation_engine.particles().size();
    const std::size_t current_pairs =
        simulation_engine.metrics().neighbor_pairs;
    const std::uint64_t estimated_neighbors =
        particle_count == 0 ? 16 :
        (std::max)(std::uint64_t{16},
            static_cast<std::uint64_t>(current_pairs) * 2 /
                particle_count);
    constexpr std::uint64_t estimated_particle_bytes = 1024;
    constexpr std::uint64_t estimated_neighbor_pair_bytes = 16;
    const std::uint64_t estimated_bytes_per_molecule =
        estimated_particle_bytes +
        estimated_neighbors * estimated_neighbor_pair_bytes;
    const std::uint64_t projected_bytes = process_private_bytes +
        estimated_bytes_per_molecule * additional_count;
    if (projected_bytes <= ram_budget_bytes)
    {
        return true;
    }

    MessageBoxW(window,
        L"Adding the requested molecule(s) would exceed the configured RAM "
        L"budget. Increase the budget in OPT or remove molecules.",
        L"Memory budget reached", MB_OK | MB_ICONWARNING);
    return false;
}

bool ram_budget_allows_simulation_snapshot(HWND window)
{
    if (ram_budget_bytes == 0)
    {
        return true;
    }
    if (!update_process_memory_usage())
    {
        MessageBoxW(window,
            L"Unable to estimate memory for the background simulation. "
            L"Increase the RAM budget or disable it before continuing.",
            L"Memory budget", MB_OK | MB_ICONERROR);
        return false;
    }
    const std::size_t particle_count =
        simulation_engine.particles().size();
    const std::size_t pair_count =
        simulation_engine.metrics().neighbor_pairs;
    const std::size_t estimated_neighbors = particle_count == 0
        ? 16
        : (std::max)(std::size_t{16},
            (pair_count / particle_count) * 2 +
                ((pair_count % particle_count) * 2) / particle_count);
    constexpr long double estimated_particle_bytes = 1024.0L;
    constexpr long double estimated_neighbor_pair_bytes = 16.0L;
    const long double per_copy =
        static_cast<long double>(particle_count) *
        (estimated_particle_bytes +
            static_cast<long double>(estimated_neighbors) *
                estimated_neighbor_pair_bytes);
    const long double projected_bytes =
        static_cast<long double>(process_private_bytes) + per_copy;
    if (projected_bytes <= static_cast<long double>(ram_budget_bytes))
    {
        return true;
    }
    MessageBoxW(window,
        L"The configured RAM budget may not cover the background "
        L"simulation snapshots. Increase the budget or remove molecules.",
        L"Memory budget reached", MB_OK | MB_ICONWARNING);
    return false;
}

struct RamBudgetDialogState
{
    HWND edit = nullptr;
    bool done = false;
    bool accepted = false;
    std::uint64_t budget_bytes = 0;
};

LRESULT CALLBACK ram_budget_dialog_procedure(
    HWND dialog, UINT message, WPARAM w_param, LPARAM l_param)
{
    auto* state = reinterpret_cast<RamBudgetDialogState*>(
        GetWindowLongPtrW(dialog, GWLP_USERDATA));
    if (message == WM_NCCREATE)
    {
        const auto* creation =
            reinterpret_cast<const CREATESTRUCTW*>(l_param);
        state = static_cast<RamBudgetDialogState*>(
            creation->lpCreateParams);
        SetWindowLongPtrW(dialog, GWLP_USERDATA,
            reinterpret_cast<LONG_PTR>(state));
    }
    if (state == nullptr)
    {
        return DefWindowProcW(dialog, message, w_param, l_param);
    }

    if (message == WM_CREATE)
    {
        CreateWindowExW(0, L"STATIC",
            L"Set a RAM budget in megabytes (128-65536):",
            WS_CHILD | WS_VISIBLE, 18, 18, 320, 22, dialog, nullptr,
            GetModuleHandleW(nullptr), nullptr);
        state->edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_NUMBER | ES_AUTOHSCROLL,
            18, 46, 300, 26, dialog,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(101)),
            GetModuleHandleW(nullptr), nullptr);
        if (state->edit == nullptr ||
            CreateWindowExW(0, L"BUTTON", L"Apply",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                154, 86, 78, 28, dialog,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDOK)),
                GetModuleHandleW(nullptr), nullptr) == nullptr ||
            CreateWindowExW(0, L"BUTTON", L"Cancel",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                240, 86, 78, 28, dialog,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDCANCEL)),
                GetModuleHandleW(nullptr), nullptr) == nullptr)
        {
            return -1;
        }
        const std::uint64_t current_megabytes =
            ram_budget_bytes / (1024ULL * 1024ULL);
        wchar_t initial_value[24]{};
        std::swprintf(initial_value,
            sizeof(initial_value) / sizeof(initial_value[0]),
            L"%llu", static_cast<unsigned long long>(
                current_megabytes == 0 ? 1024 : current_megabytes));
        SetWindowTextW(state->edit, initial_value);
        SetFocus(state->edit);
        return 0;
    }
    if (message == WM_COMMAND && LOWORD(w_param) == IDOK)
    {
        wchar_t text[32]{};
        GetWindowTextW(state->edit, text,
            static_cast<int>(std::size(text)));
        wchar_t* end = nullptr;
        const unsigned long long megabytes = std::wcstoull(text, &end, 10);
        if (end == text || *end != L'\0' ||
            megabytes < 128 || megabytes > 65536)
        {
            MessageBoxW(dialog,
                L"Enter a whole number from 128 to 65536 MB.",
                L"Invalid RAM budget", MB_OK | MB_ICONWARNING);
            SetFocus(state->edit);
            return 0;
        }
        state->budget_bytes = megabytes * 1024ULL * 1024ULL;
        state->accepted = true;
        state->done = true;
        DestroyWindow(dialog);
        return 0;
    }
    if ((message == WM_COMMAND && LOWORD(w_param) == IDCANCEL) ||
        message == WM_CLOSE)
    {
        state->done = true;
        DestroyWindow(dialog);
        return 0;
    }
    return DefWindowProcW(dialog, message, w_param, l_param);
}

void set_custom_ram_budget(HWND owner)
{
    static constexpr wchar_t dialog_class_name[] =
        L"BonderiumRamBudgetDialog";
    static bool class_registered = false;
    if (!class_registered)
    {
        WNDCLASSEXW window_class{};
        window_class.cbSize = sizeof(window_class);
        window_class.lpfnWndProc = ram_budget_dialog_procedure;
        window_class.hInstance = GetModuleHandleW(nullptr);
        window_class.hCursor =
            LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        window_class.hbrBackground =
            reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        window_class.lpszClassName = dialog_class_name;
        if (RegisterClassExW(&window_class) == 0 &&
            GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        {
            MessageBoxW(owner, L"Unable to open the RAM budget editor.",
                L"Memory budget", MB_OK | MB_ICONERROR);
            return;
        }
        class_registered = true;
    }

    RamBudgetDialogState state;
    RECT owner_rect{};
    GetWindowRect(owner, &owner_rect);
    const int left = owner_rect.left +
        ((owner_rect.right - owner_rect.left) - 350) / 2;
    const int top = owner_rect.top +
        ((owner_rect.bottom - owner_rect.top) - 155) / 2;
    HWND dialog = CreateWindowExW(WS_EX_DLGMODALFRAME,
        dialog_class_name, L"RAM budget",
        WS_CAPTION | WS_SYSMENU | WS_POPUP,
        left, top, 350, 155, owner, nullptr, GetModuleHandleW(nullptr), &state);
    if (dialog == nullptr)
    {
        MessageBoxW(owner, L"Unable to create the RAM budget editor.",
            L"Memory budget", MB_OK | MB_ICONERROR);
        return;
    }

    EnableWindow(owner, FALSE);
    ShowWindow(dialog, SW_SHOW);
    UpdateWindow(dialog);
    MSG message{};
    while (!state.done)
    {
        const BOOL result = GetMessageW(&message, nullptr, 0, 0);
        if (result == 0)
        {
            PostQuitMessage(static_cast<int>(message.wParam));
            state.done = true;
            break;
        }
        if (result == -1)
        {
            state.done = true;
            DestroyWindow(dialog);
            EnableWindow(owner, TRUE);
            MessageBoxW(owner, L"The RAM budget editor could not continue.",
                L"Memory budget", MB_OK | MB_ICONERROR);
            return;
        }
        if (!IsDialogMessageW(dialog, &message))
        {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);
    if (state.accepted)
    {
        ram_budget_bytes = state.budget_bytes;
        update_process_memory_usage();
        InvalidateRect(owner, nullptr, FALSE);
    }
}

void restart_application(HWND window)
{
    const int choice = MessageBoxW(window,
        L"Bonderium will close and start again. Molecules and simulation "
        L"state that have not been saved will be lost. Restart now?",
        L"Restart Bonderium", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2);
    if (choice != IDYES)
    {
        return;
    }
    if (!save_user_settings(window))
    {
        return;
    }

    wchar_t executable_path[MAX_PATH]{};
    SetLastError(ERROR_SUCCESS);
    const DWORD path_length = GetModuleFileNameW(
        nullptr, executable_path, static_cast<DWORD>(std::size(executable_path)));
    if (path_length == 0 ||
        path_length >= static_cast<DWORD>(std::size(executable_path)))
    {
        MessageBoxW(window, L"Unable to locate the Bonderium executable.",
            L"Restart Bonderium", MB_OK | MB_ICONERROR);
        return;
    }

    const HINSTANCE launch_result = ShellExecuteW(window, L"open",
        executable_path, nullptr, nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(launch_result) <= 32)
    {
        MessageBoxW(window, L"Unable to start a replacement Bonderium process.",
            L"Restart Bonderium", MB_OK | MB_ICONERROR);
        return;
    }

    PostMessageW(window, WM_CLOSE, 0, 0);
}

bool set_window_long_checked(HWND window, int index, LONG_PTR value)
{
    SetLastError(ERROR_SUCCESS);
    SetWindowLongPtrW(window, index, value);
    return GetLastError() == ERROR_SUCCESS;
}

void show_graphics_menu(HWND window, bool force_popup)
{
    if (separate_interface_windows && !force_popup)
    {
        show_detached_settings_window(window);
        return;
    }

    HMENU menu = CreatePopupMenu();
    if (menu == nullptr)
    {
        MessageBoxW(window, L"Unable to open graphics settings.",
            L"Bonderium", MB_OK | MB_ICONERROR);
        return;
    }
    HMENU project_menu = CreatePopupMenu();
    if (project_menu == nullptr)
    {
        DestroyMenu(menu);
        MessageBoxW(window, L"Unable to open project actions.",
            L"Bonderium", MB_OK | MB_ICONERROR);
        return;
    }

    UINT fullscreen_flags = MF_STRING;
    if (separate_interface_windows)
    {
        fullscreen_flags |= MF_DISABLED | MF_GRAYED;
    }
    if (fullscreen)
    {
        fullscreen_flags |= MF_CHECKED;
    }
    UINT grid_flags = MF_STRING;
    if (grid_visible)
    {
        grid_flags |= MF_CHECKED;
    }
    const UINT fps_overlay_flags =
        MF_STRING | (fps_overlay_visible ? MF_CHECKED : 0);
    const UINT quality_performance_flags =
        MF_STRING | (graphics_quality == GraphicsQuality::performance
                ? MF_CHECKED : 0);
    const UINT quality_balanced_flags =
        MF_STRING | (graphics_quality == GraphicsQuality::balanced
                ? MF_CHECKED : 0);
    const UINT quality_high_flags =
        MF_STRING | (graphics_quality == GraphicsQuality::quality
                ? MF_CHECKED : 0);
    const auto ram_option_flags = [](std::uint64_t bytes) {
        return MF_STRING |
            (ram_budget_bytes == bytes ? MF_CHECKED : 0);
    };
    const UINT custom_ram_flags =
        MF_STRING |
        (ram_budget_bytes != 0 &&
                ram_budget_bytes != 256ULL * 1024 * 1024 &&
                ram_budget_bytes != 512ULL * 1024 * 1024 &&
                ram_budget_bytes != 1024ULL * 1024 * 1024 &&
                ram_budget_bytes != 2ULL * 1024 * 1024 * 1024 &&
                ram_budget_bytes != 4ULL * 1024 * 1024 * 1024 &&
                ram_budget_bytes != 8ULL * 1024 * 1024 * 1024
            ? MF_CHECKED : 0);

    const bool project_menu_ready =
        AppendMenuW(project_menu, MF_STRING, menu_open_project,
            L"Open project...") &&
        AppendMenuW(project_menu, MF_STRING, menu_save_project,
            L"Save project as...");
    const bool project_menu_attached = project_menu_ready &&
        AppendMenuW(menu, MF_POPUP,
            reinterpret_cast<UINT_PTR>(project_menu), L"Project");
    const bool menu_ready = project_menu_attached &&
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr) &&
        AppendMenuW(menu, fullscreen_flags, menu_toggle_fullscreen,
            L"Fullscreen  (F11)") &&
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr) &&
        AppendMenuW(menu, MF_STRING |
                (separate_interface_windows ? MF_CHECKED : 0),
            menu_separate_interface,
            L"Панели и инструменты в отдельном окне") &&
        AppendMenuW(menu, MF_STRING |
                (separate_interface_windows ? 0 : MF_GRAYED),
            menu_open_detached_settings, L"Открыть отдельное окно настроек") &&
        AppendMenuW(menu, MF_STRING, menu_open_charts,
            L"Окно графиков и записи данных") &&
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr) &&
        AppendMenuW(menu, MF_STRING | MF_DISABLED, 0, L"Rendering quality") &&
        AppendMenuW(menu, quality_performance_flags,
            menu_quality_performance, L"Performance") &&
        AppendMenuW(menu, quality_balanced_flags,
            menu_quality_balanced, L"Balanced") &&
        AppendMenuW(menu, quality_high_flags,
            menu_quality_high, L"High quality") &&
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr) &&
        AppendMenuW(menu, grid_flags, menu_toggle_grid, L"Show grid") &&
        AppendMenuW(menu, fps_overlay_flags, menu_toggle_fps_overlay,
            L"Show FPS overlay") &&
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr) &&
        AppendMenuW(menu, MF_STRING | MF_DISABLED, 0, L"RAM budget") &&
        AppendMenuW(menu, ram_option_flags(0),
            menu_ram_unlimited, L"Unlimited") &&
        AppendMenuW(menu, ram_option_flags(256ULL * 1024 * 1024),
            menu_ram_256_mb, L"256 MB") &&
        AppendMenuW(menu, ram_option_flags(512ULL * 1024 * 1024),
            menu_ram_512_mb, L"512 MB") &&
        AppendMenuW(menu, ram_option_flags(1024ULL * 1024 * 1024),
            menu_ram_1_gb, L"1 GB") &&
        AppendMenuW(menu, ram_option_flags(2ULL * 1024 * 1024 * 1024),
            menu_ram_2_gb, L"2 GB") &&
        AppendMenuW(menu, ram_option_flags(4ULL * 1024 * 1024 * 1024),
            menu_ram_4_gb, L"4 GB") &&
        AppendMenuW(menu, ram_option_flags(8ULL * 1024 * 1024 * 1024),
            menu_ram_8_gb, L"8 GB") &&
        AppendMenuW(menu, custom_ram_flags, menu_ram_custom, L"Custom...");
    if (!menu_ready)
    {
        DestroyMenu(menu);
        if (!project_menu_attached)
        {
            DestroyMenu(project_menu);
        }
        MessageBoxW(window, L"Unable to build the graphics settings menu.",
            L"Bonderium", MB_OK | MB_ICONERROR);
        return;
    }

    RECT client_area{};
    GetClientRect(window, &client_area);
    const RECT button = graphics_tool_area(client_area);
    POINT menu_position{button.left, button.bottom};
    ClientToScreen(window, &menu_position);
    SetForegroundWindow(window);
    const UINT command = TrackPopupMenu(menu,
        TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON,
        menu_position.x, menu_position.y, 0, window, nullptr);
    DestroyMenu(menu);

    switch (command)
    {
    case menu_toggle_fullscreen:
        toggle_fullscreen(window);
        break;
    case menu_separate_interface:
        set_separate_interface_windows(window, !separate_interface_windows);
        break;
    case menu_open_detached_settings:
        show_detached_settings_window(window);
        break;
    case menu_open_charts:
        show_chart_window(window);
        break;
    case menu_open_project:
        open_project_dialog(window);
        break;
    case menu_save_project:
        save_project_dialog(window);
        break;
    case menu_quality_performance:
        graphics_quality = GraphicsQuality::performance;
        InvalidateRect(window, nullptr, FALSE);
        break;
    case menu_quality_balanced:
        graphics_quality = GraphicsQuality::balanced;
        InvalidateRect(window, nullptr, FALSE);
        break;
    case menu_quality_high:
        graphics_quality = GraphicsQuality::quality;
        InvalidateRect(window, nullptr, FALSE);
        break;
    case menu_toggle_grid:
        grid_visible = !grid_visible;
        InvalidateRect(window, nullptr, FALSE);
        break;
    case menu_toggle_fps_overlay:
    {
        fps_overlay_visible = !fps_overlay_visible;
        const RECT scene = scene_area(client_area);
        InvalidateRect(window, &scene, FALSE);
        break;
    }
    case menu_ram_unlimited:
        ram_budget_bytes = 0;
        InvalidateRect(window, nullptr, FALSE);
        break;
    case menu_ram_256_mb:
        ram_budget_bytes = 256ULL * 1024 * 1024;
        InvalidateRect(window, nullptr, FALSE);
        break;
    case menu_ram_512_mb:
        ram_budget_bytes = 512ULL * 1024 * 1024;
        InvalidateRect(window, nullptr, FALSE);
        break;
    case menu_ram_1_gb:
        ram_budget_bytes = 1024ULL * 1024 * 1024;
        InvalidateRect(window, nullptr, FALSE);
        break;
    case menu_ram_2_gb:
        ram_budget_bytes = 2ULL * 1024 * 1024 * 1024;
        InvalidateRect(window, nullptr, FALSE);
        break;
    case menu_ram_4_gb:
        ram_budget_bytes = 4ULL * 1024 * 1024 * 1024;
        InvalidateRect(window, nullptr, FALSE);
        break;
    case menu_ram_8_gb:
        ram_budget_bytes = 8ULL * 1024 * 1024 * 1024;
        InvalidateRect(window, nullptr, FALSE);
        break;
    case menu_ram_custom:
        set_custom_ram_budget(window);
        break;
    default:
        break;
    }
}

void show_panels_menu(HWND window)
{
    HMENU menu = CreatePopupMenu();
    if (menu == nullptr)
    {
        MessageBoxW(window, L"Unable to open panel visibility settings.",
            L"Bonderium", MB_OK | MB_ICONERROR);
        return;
    }
    const bool menu_ready =
        AppendMenuW(menu, MF_STRING |
                (toolbar_visible ? MF_CHECKED : 0),
            menu_panel_toolbar, L"Top toolbar") &&
        AppendMenuW(menu, MF_STRING |
                (footer_visible ? MF_CHECKED : 0),
            menu_panel_footer, L"Bottom status panel") &&
        AppendMenuW(menu, MF_STRING |
                (tools_panel_visible ? MF_CHECKED : 0),
            menu_panel_tools, L"Tools panel");
    if (!menu_ready)
    {
        DestroyMenu(menu);
        MessageBoxW(window, L"Unable to build panel visibility settings.",
            L"Bonderium", MB_OK | MB_ICONERROR);
        return;
    }

    POINT menu_position{};
    GetCursorPos(&menu_position);
    SetForegroundWindow(window);
    const UINT command = TrackPopupMenu(menu,
        TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON,
        menu_position.x, menu_position.y, 0, window, nullptr);
    DestroyMenu(menu);
    switch (command)
    {
    case menu_panel_toolbar:
        toolbar_visible = !toolbar_visible;
        break;
    case menu_panel_footer:
        footer_visible = !footer_visible;
        break;
    case menu_panel_tools:
        tools_panel_visible = !tools_panel_visible;
        break;
    default:
        return;
    }
    InvalidateRect(window, nullptr, FALSE);
}

void resize_detached_interface_window(HWND window)
{
    if (detached_interface_window == nullptr)
    {
        return;
    }

    RECT client_area{};
    GetClientRect(window, &client_area);
    RECT outer_area{0, 0, client_area.right, 500};
    const DWORD style = static_cast<DWORD>(
        GetWindowLongPtrW(detached_interface_window, GWL_STYLE));
    const DWORD extended_style = static_cast<DWORD>(
        GetWindowLongPtrW(detached_interface_window, GWL_EXSTYLE));
    if (!AdjustWindowRectEx(&outer_area, style, FALSE, extended_style))
    {
        MessageBoxW(window,
            L"Не удалось изменить размер отдельного окна панелей.",
            L"Bonderium", MB_OK | MB_ICONERROR);
        return;
    }
    const int width = outer_area.right - outer_area.left;
    const int height = outer_area.bottom - outer_area.top;
    RECT main_rect{};
    if (!GetWindowRect(window, &main_rect))
    {
        MessageBoxW(window,
            L"Не удалось определить положение главного окна.",
            L"Bonderium", MB_OK | MB_ICONERROR);
        return;
    }
    const HMONITOR monitor =
        MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
    MONITORINFO monitor_info{};
    monitor_info.cbSize = sizeof(monitor_info);
    if (!GetMonitorInfoW(monitor, &monitor_info))
    {
        MessageBoxW(window,
            L"Не удалось определить рабочую область экрана.",
            L"Bonderium", MB_OK | MB_ICONERROR);
        return;
    }
    const int work_left = static_cast<int>(monitor_info.rcWork.left);
    const int work_top = static_cast<int>(monitor_info.rcWork.top);
    const int work_right = static_cast<int>(monitor_info.rcWork.right);
    const int work_bottom = static_cast<int>(monitor_info.rcWork.bottom);
    int left = main_rect.right + 8;
    if (left + width > work_right)
    {
        const int left_of_main = main_rect.left - width - 8;
        left = left_of_main >= work_left
            ? left_of_main
            : (std::max)(work_left, work_right - width);
    }
    left = (std::clamp)(left, work_left,
        (std::max)(work_left, work_right - width));
    const int top = (std::clamp)(static_cast<int>(main_rect.top), work_top,
        (std::max)(work_top, work_bottom - height));
    if (!SetWindowPos(detached_interface_window, HWND_TOP, left, top,
            width, height, SWP_NOACTIVATE))
    {
        MessageBoxW(window,
            L"Не удалось синхронизировать размер окна панелей.",
            L"Bonderium", MB_OK | MB_ICONERROR);
    }
}

LRESULT CALLBACK detached_interface_procedure(
    HWND window, UINT message, WPARAM w_param, LPARAM l_param)
{
    if (message == WM_ERASEBKGND)
    {
        return 1;
    }
    if (message == WM_CREATE)
    {
        SetTimer(window, 1, 300, nullptr);
        return 0;
    }
    if (message == WM_TIMER)
    {
        if (w_param == button_help_timer_id)
        {
            show_delayed_button_help(window);
            return 0;
        }
        InvalidateRect(window, nullptr, FALSE);
        return 0;
    }
    if (message == WM_PAINT)
    {
        PAINTSTRUCT paint{};
        HDC context = BeginPaint(window, &paint);
        RECT client_area{};
        GetClientRect(window, &client_area);
        fill_rectangle(context, client_area, canvas_color);
        if (small_font != nullptr)
        {
            draw_workspace_rail(context, client_area);
        }
        if (toolbar_visible)
        {
            draw_toolbar_overlay(context, client_area);
        }
        if (tools_panel_visible)
        {
            draw_tools_panel_overlay(context, client_area);
        }
        if (footer_visible)
        {
            draw_footer_overlay(context, client_area);
        }
        draw_status_bar_overlay(context, client_area);
        if (button_help_visible && button_help_window == window)
        {
            draw_button_help(context, client_area);
        }
        EndPaint(window, &paint);
        return 0;
    }
    if (message == WM_MOUSEMOVE)
    {
        TRACKMOUSEEVENT tracking{};
        tracking.cbSize = sizeof(tracking);
        tracking.dwFlags = TME_LEAVE;
        tracking.hwndTrack = window;
        TrackMouseEvent(&tracking);
        RECT client_area{};
        GetClientRect(window, &client_area);
        update_button_hover(window, client_area, POINT{
            static_cast<short>(LOWORD(l_param)),
            static_cast<short>(HIWORD(l_param))});
        return 0;
    }
    if (message == WM_MOUSELEAVE)
    {
        RECT client_area{};
        GetClientRect(window, &client_area);
        update_button_hover(window, client_area, POINT{-1, -1});
        return 0;
    }
    if (message == WM_LBUTTONDOWN)
    {
        if (main_window == nullptr)
        {
            return 0;
        }
        dismiss_button_help(window);
        const POINT position{
            static_cast<short>(LOWORD(l_param)),
            static_cast<short>(HIWORD(l_param))};
        RECT client_area{};
        GetClientRect(window, &client_area);
        const RECT toolbar = toolbar_area(client_area);
        const RECT rail{client_area.left,
            client_area.top + (toolbar_visible ? toolbar_height : 0),
            client_area.left + workspace_rail_width,
            client_area.bottom};
        const RECT tools = tools_panel_area(client_area);
        const bool on_rail = PtInRect(&rail, position);
        if (on_rail)
        {
            const WorkspacePage pages[]{
                WorkspacePage::objects,
                WorkspacePage::dynamics,
                WorkspacePage::experiments,
                WorkspacePage::thermodynamics,
                WorkspacePage::model_info,
                WorkspacePage::settings};
            for (const WorkspacePage page : pages)
            {
                const RECT category = workspace_category_area(client_area, page);
                if (PtInRect(&category, position))
                {
                    if (page == WorkspacePage::calculator)
                    {
                        show_calculator_window(main_window);
                        return 0;
                    }
                    workspace_page = workspace_page == page
                        ? WorkspacePage::closed : page;
                    tools_panel_visible =
                        workspace_page != WorkspacePage::closed;
                    InvalidateRect(window, nullptr, FALSE);
                    return 0;
                }
            }
        }
        const bool on_toolbar = toolbar_visible &&
            PtInRect(&toolbar, position);
        const bool on_tools = tools_panel_visible &&
            PtInRect(&tools, position);
        const RECT footer = footer_area(client_area);
        const bool on_footer = footer_visible &&
            PtInRect(&footer, position);
        if (!on_toolbar && !on_rail && !on_tools && !on_footer)
        {
            return 0;
        }
        SendMessageW(main_window, WM_LBUTTONDOWN, w_param, l_param);
        InvalidateRect(window, nullptr, FALSE);
        return 0;
    }
    if (message == WM_KEYDOWN && main_window != nullptr)
    {
        SendMessageW(main_window, message, w_param, l_param);
        InvalidateRect(window, nullptr, FALSE);
        return 0;
    }
    if (message == WM_CLOSE)
    {
        set_separate_interface_windows(main_window, false);
        return 0;
    }
    if (message == WM_DESTROY)
    {
        KillTimer(window, 1);
        if (detached_interface_window == window)
        {
            detached_interface_window = nullptr;
        }
        return 0;
    }
    return DefWindowProcW(window, message, w_param, l_param);
}

LRESULT CALLBACK detached_settings_procedure(
    HWND window, UINT message, WPARAM w_param, LPARAM l_param)
{
    if (message == WM_ERASEBKGND)
    {
        RECT client_area{};
        GetClientRect(window, &client_area);
        if (detached_settings_background != nullptr)
        {
            FillRect(reinterpret_cast<HDC>(w_param), &client_area,
                detached_settings_background);
        }
        return 1;
    }
    if (message == WM_CREATE)
    {
        detached_settings_background = CreateSolidBrush(toolbar_color);
        if (detached_settings_background == nullptr)
        {
            return -1;
        }
        if (CreateWindowExW(0, L"STATIC",
                L"Сцена остаётся в отдельном оконном режиме.",
            WS_CHILD | WS_VISIBLE, 18, 18, 500, 24, window, nullptr,
                GetModuleHandleW(nullptr), nullptr) == nullptr ||
            CreateWindowExW(0, L"STATIC",
                L"Полный экран недоступен, пока окна не объединены.",
            WS_CHILD | WS_VISIBLE, 18, 46, 500, 24, window, nullptr,
                GetModuleHandleW(nullptr), nullptr) == nullptr ||
            CreateWindowExW(0, L"BUTTON", L"Настройки графики...",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
            18, 92, 155, 32, window,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(102)),
                GetModuleHandleW(nullptr), nullptr) == nullptr ||
        CreateWindowExW(0, L"BUTTON", L"Окно графиков",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
            182, 92, 145, 32, window,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(103)),
            GetModuleHandleW(nullptr), nullptr) == nullptr ||
        CreateWindowExW(0, L"BUTTON", L"Объединить окна",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
            336, 92, 170, 32, window,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(101)),
                GetModuleHandleW(nullptr), nullptr) == nullptr)
        {
            return -1;
        }
        return 0;
    }
    if (message == WM_CTLCOLORSTATIC)
    {
        HDC context = reinterpret_cast<HDC>(w_param);
        SetTextColor(context, primary_text_color);
        SetBkColor(context, toolbar_color);
        return reinterpret_cast<LRESULT>(detached_settings_background);
    }
    if (message == WM_DRAWITEM)
    {
        const auto* item = reinterpret_cast<const DRAWITEMSTRUCT*>(l_param);
        fill_rectangle(item->hDC, item->rcItem, surface_color);
        draw_line(item->hDC, item->rcItem.left, item->rcItem.top,
            item->rcItem.right, item->rcItem.top, border_color);
        draw_line(item->hDC, item->rcItem.left, item->rcItem.bottom - 1,
            item->rcItem.right, item->rcItem.bottom - 1, border_color);
        draw_line(item->hDC, item->rcItem.left, item->rcItem.top,
            item->rcItem.left, item->rcItem.bottom, border_color);
        draw_line(item->hDC, item->rcItem.right - 1, item->rcItem.top,
            item->rcItem.right - 1, item->rcItem.bottom, border_color);
        wchar_t label[80]{};
        GetWindowTextW(item->hwndItem, label,
            static_cast<int>(std::size(label)));
        SetBkMode(item->hDC, TRANSPARENT);
        SetTextColor(item->hDC, primary_text_color);
        HFONT previous_font = nullptr;
        if (button_font != nullptr)
        {
            previous_font = static_cast<HFONT>(
                SelectObject(item->hDC, button_font));
        }
        RECT text_area = item->rcItem;
        DrawTextW(item->hDC, label, -1, &text_area,
            DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        if (previous_font != nullptr)
        {
            SelectObject(item->hDC, previous_font);
        }
        return TRUE;
    }
    if (message == WM_COMMAND)
    {
        switch (LOWORD(w_param))
        {
        case 101:
            set_separate_interface_windows(main_window, false);
            return 0;
        case 102:
            if (main_window != nullptr)
            {
                show_graphics_menu(main_window, true);
            }
            return 0;
        case 103:
            if (main_window != nullptr)
            {
                show_chart_window(main_window);
            }
            return 0;
        default:
            break;
        }
    }
    if (message == WM_CLOSE)
    {
        DestroyWindow(window);
        return 0;
    }
    if (message == WM_DESTROY && detached_settings_window == window)
    {
        detached_settings_window = nullptr;
        if (detached_settings_background != nullptr)
        {
            DeleteObject(detached_settings_background);
            detached_settings_background = nullptr;
        }
        return 0;
    }
    return DefWindowProcW(window, message, w_param, l_param);
}

void set_separate_interface_windows(HWND window, bool enabled)
{
    if (enabled == separate_interface_windows)
    {
        return;
    }
    if (!enabled)
    {
        separate_interface_windows = false;
        if (detached_settings_window != nullptr)
        {
            DestroyWindow(detached_settings_window);
            detached_settings_window = nullptr;
        }
        if (detached_interface_window != nullptr)
        {
            DestroyWindow(detached_interface_window);
            detached_interface_window = nullptr;
        }
        if (window != nullptr)
        {
            InvalidateRect(window, nullptr, FALSE);
        }
        return;
    }
    if (window == nullptr)
    {
        return;
    }
    if (fullscreen)
    {
        toggle_fullscreen(window);
        if (fullscreen)
        {
            return;
        }
    }

    static bool interface_class_registered = false;
    if (!interface_class_registered)
    {
        WNDCLASSEXW window_class{};
        window_class.cbSize = sizeof(window_class);
        window_class.lpfnWndProc = detached_interface_procedure;
        window_class.hInstance = GetModuleHandleW(nullptr);
        window_class.hCursor =
            LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        window_class.hbrBackground = nullptr;
        window_class.lpszClassName = detached_interface_class_name;
        if (RegisterClassExW(&window_class) == 0 &&
            GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        {
            MessageBoxW(window,
                L"Не удалось зарегистрировать окно панелей.",
                L"Bonderium", MB_OK | MB_ICONERROR);
            return;
        }
        interface_class_registered = true;
    }

    RECT main_rect{};
    RECT client_area{};
    GetWindowRect(window, &main_rect);
    GetClientRect(window, &client_area);
    RECT detached_rect{0, 0, client_area.right, 500};
    if (!AdjustWindowRectEx(&detached_rect, WS_OVERLAPPEDWINDOW,
            FALSE, 0))
    {
        MessageBoxW(window,
            L"Не удалось определить размер окна панелей.",
            L"Bonderium", MB_OK | MB_ICONERROR);
        return;
    }
    detached_interface_window = CreateWindowExW(0,
        detached_interface_class_name,
        localized_text(L"Bonderium — панели и инструменты",
            L"Bonderium — Panels and Tools"),
        WS_OVERLAPPEDWINDOW & ~WS_THICKFRAME & ~WS_MAXIMIZEBOX,
        main_rect.right + 8, main_rect.top,
        detached_rect.right - detached_rect.left,
        detached_rect.bottom - detached_rect.top,
        window, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (detached_interface_window == nullptr)
    {
        MessageBoxW(window,
            L"Не удалось создать окно панелей.",
            L"Bonderium", MB_OK | MB_ICONERROR);
        return;
    }

    separate_interface_windows = true;
    ShowWindow(detached_interface_window, SW_SHOW);
    resize_detached_interface_window(window);
    SetForegroundWindow(detached_interface_window);
    BringWindowToTop(detached_interface_window);
    InvalidateRect(window, nullptr, FALSE);
    UpdateWindow(detached_interface_window);
}

void show_detached_settings_window(HWND owner)
{
    if (detached_settings_window != nullptr)
    {
        ShowWindow(detached_settings_window, SW_SHOW);
        SetForegroundWindow(detached_settings_window);
        return;
    }

    static bool settings_class_registered = false;
    if (!settings_class_registered)
    {
        WNDCLASSEXW window_class{};
        window_class.cbSize = sizeof(window_class);
        window_class.lpfnWndProc = detached_settings_procedure;
        window_class.hInstance = GetModuleHandleW(nullptr);
        window_class.hCursor =
            LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        window_class.hbrBackground = nullptr;
        window_class.lpszClassName = detached_settings_class_name;
        if (RegisterClassExW(&window_class) == 0 &&
            GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        {
            MessageBoxW(owner,
                L"Unable to register the separate settings window.",
                L"Bonderium", MB_OK | MB_ICONERROR);
            return;
        }
        settings_class_registered = true;
    }

    RECT owner_rect{};
    GetWindowRect(owner, &owner_rect);
    detached_settings_window = CreateWindowExW(WS_EX_DLGMODALFRAME,
        detached_settings_class_name,
        localized_text(L"Bonderium — настройки окна",
            L"Bonderium — Window Settings"),
        WS_CAPTION | WS_SYSMENU | WS_POPUP,
        owner_rect.left + 40, owner_rect.top + 40, 540, 180,
        owner, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (detached_settings_window == nullptr)
    {
        MessageBoxW(owner,
            L"Unable to create the separate settings window.",
            L"Bonderium", MB_OK | MB_ICONERROR);
        return;
    }
    ShowWindow(detached_settings_window, SW_SHOW);
    UpdateWindow(detached_settings_window);
}

LRESULT CALLBACK input_dialog_procedure(
    HWND dialog, UINT message, WPARAM w_param, LPARAM l_param)
{
    auto* state = reinterpret_cast<InputDialogState*>(
        GetWindowLongPtrW(dialog, GWLP_USERDATA));
    if (message == WM_NCCREATE)
    {
        const auto* creation =
            reinterpret_cast<const CREATESTRUCTW*>(l_param);
        state = static_cast<InputDialogState*>(creation->lpCreateParams);
        SetWindowLongPtrW(dialog, GWLP_USERDATA,
            reinterpret_cast<LONG_PTR>(state));
    }
    if (state == nullptr)
    {
        return DefWindowProcW(dialog, message, w_param, l_param);
    }
    if (message == WM_CREATE)
    {
        for (std::size_t index = 0; index < state->field_count; ++index)
        {
            const int top = 16 + static_cast<int>(index) * 54;
            CreateWindowExW(0, L"STATIC", state->labels[index],
                WS_CHILD | WS_VISIBLE, 18, top, 360, 20, dialog, nullptr,
                GetModuleHandleW(nullptr), nullptr);
            state->edits[index] = CreateWindowExW(WS_EX_CLIENTEDGE,
                L"EDIT", state->values[index],
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                18, top + 22, 360, 25, dialog,
                reinterpret_cast<HMENU>(
                    static_cast<INT_PTR>(101 + index)),
                GetModuleHandleW(nullptr), nullptr);
            if (state->edits[index] == nullptr)
            {
                return -1;
            }
        }
        const int buttons_top =
            24 + static_cast<int>(state->field_count) * 54;
        if (CreateWindowExW(0, L"BUTTON", L"Применить",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                210, buttons_top, 80, 28, dialog,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDOK)),
                GetModuleHandleW(nullptr), nullptr) == nullptr ||
            CreateWindowExW(0, L"BUTTON", L"Отмена",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                298, buttons_top, 80, 28, dialog,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDCANCEL)),
                GetModuleHandleW(nullptr), nullptr) == nullptr)
        {
            return -1;
        }
        SetFocus(state->edits[0]);
        return 0;
    }
    if (message == WM_COMMAND && LOWORD(w_param) == IDOK)
    {
        for (std::size_t index = 0; index < state->field_count; ++index)
        {
            GetWindowTextW(state->edits[index], state->values[index],
                static_cast<int>(std::size(state->values[index])));
        }
        state->accepted = true;
        state->done = true;
        DestroyWindow(dialog);
        return 0;
    }
    if ((message == WM_COMMAND && LOWORD(w_param) == IDCANCEL) ||
        message == WM_CLOSE)
    {
        state->done = true;
        DestroyWindow(dialog);
        return 0;
    }
    return DefWindowProcW(dialog, message, w_param, l_param);
}

bool show_input_dialog(HWND owner, InputDialogState& state)
{
    static constexpr wchar_t dialog_class_name[] =
        L"BonderiumInputDialog";
    static bool class_registered = false;
    if (!class_registered)
    {
        WNDCLASSEXW window_class{};
        window_class.cbSize = sizeof(window_class);
        window_class.lpfnWndProc = input_dialog_procedure;
        window_class.hInstance = GetModuleHandleW(nullptr);
        window_class.hCursor =
            LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        window_class.hbrBackground =
            reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        window_class.lpszClassName = dialog_class_name;
        if (RegisterClassExW(&window_class) == 0 &&
            GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        {
            MessageBoxW(owner, L"Не удалось открыть окно ввода.",
                L"Bonderium", MB_OK | MB_ICONERROR);
            return false;
        }
        class_registered = true;
    }

    const int height = 90 + static_cast<int>(state.field_count) * 54;
    RECT owner_rect{};
    GetWindowRect(owner, &owner_rect);
    const int left = owner_rect.left +
        ((owner_rect.right - owner_rect.left) - 410) / 2;
    const int top = owner_rect.top +
        ((owner_rect.bottom - owner_rect.top) - height) / 2;
    HWND dialog = CreateWindowExW(WS_EX_DLGMODALFRAME,
        dialog_class_name, state.title,
        WS_CAPTION | WS_SYSMENU | WS_POPUP,
        left, top, 410, height, owner, nullptr,
        GetModuleHandleW(nullptr), &state);
    if (dialog == nullptr)
    {
        MessageBoxW(owner, L"Не удалось создать окно ввода.",
            L"Bonderium", MB_OK | MB_ICONERROR);
        return false;
    }

    EnableWindow(owner, FALSE);
    ShowWindow(dialog, SW_SHOW);
    UpdateWindow(dialog);
    MSG message{};
    while (!state.done)
    {
        const BOOL result = GetMessageW(&message, nullptr, 0, 0);
        if (result == 0)
        {
            PostQuitMessage(static_cast<int>(message.wParam));
            state.done = true;
            break;
        }
        if (result == -1)
        {
            DestroyWindow(dialog);
            EnableWindow(owner, TRUE);
            MessageBoxW(owner, L"Окно ввода было неожиданно закрыто.",
                L"Bonderium", MB_OK | MB_ICONERROR);
            return false;
        }
        if (!IsDialogMessageW(dialog, &message))
        {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);
    return state.accepted;
}

void show_help(HWND window)
{
    const wchar_t* russian_help =
        L"ГОРЯЧИЕ КЛАВИШИ\n"
        L"W A S D / стрелки  Перемещение камеры\n"
        L"Q / E  Камера вниз / вверх (только 3D)\n"
        L"Правая кнопка мыши + движение  Вращение камеры\n"
        L"Средняя кнопка мыши + движение  Панорамирование\n"
        L"Колесо мыши  Масштабирование\n"
        L"Ползунок TIME  Скорость симуляционного времени, 0,25×–4×\n"
        L"Home  Сброс камеры\n"
        L"F11  Полноэкранный режим\n"
        L"F2  Показать или скрыть панели\n"
        L"F1  Открыть эту справку\n"
        L"C  Разместить атом выбранного элемента\n"
        L"B  Создать связь между двумя атомами\n"
        L"Пробел  Запустить или приостановить симуляцию\n"
        L"[ / ]  Изменить заряд выбранного атома\n"
        L"Shift + [ / ]  Изменить целевую температуру\n"
        L"Esc  Отменить размещение атома или создание связи\n"
        L"2 / 3  Переключить размерность симуляции\n"
        L"\nИНСТРУМЕНТЫ И НАСТРОЙКИ\n"
        L"SELECT / SPRING / FORCE  Выбор режима взаимодействия\n"
        L"Левая панель  Объекты, термодинамика, динамика, лаборатория, настройки\n"
        L"Настройки → Оформление  Выбор одного из пяти стилей\n"
        L"Динамика  Параметры симуляции и окно графиков\n"
        L"Лаборатория  Таблица 118 элементов и инструменты опытов\n"
        L"\nИНСТРУМЕНТЫ И СЦЕНАРИИ\n"
        L"В разделе Объекты включите выбор нескольких и щёлкайте молекулы, "
        L"чтобы добавить их в группу или убрать из неё.\n"
        L"Таблица элементов: поиск по названию, символу или атомному номеру; "
        L"выбранный элемент используется при создании атомов.\n"
        L"В Лаборатории можно настроить параметры частиц, задать тепловые "
        L"скорости, инвертировать заряды и создать газ, ионную пару, H₂O или NaCl.\n"
        L"Заморозка переключает выбранные молекулы между неподвижным и "
        L"подвижным состоянием.\n"
        L"Квадратная решётка запрашивает количество молекул; затем протяните "
        L"квадрат в сцене для равномерного размещения.\n"
        L"В сценарий можно добавить шаг силы для выбранных молекул или шаг "
        L"создания решётки по нарисованному квадрату.\n"
        L"Стена: протяните отрезок в 2D или прямоугольник в 3D; координаты "
        L"стены привязываются к целым значениям.\n"
        L"В 2D молекулы остаются в плоскости XY; переключатель размерности "
        L"находится в разделе Объекты.\n"
        L"Модель использует классическую динамику в приведённых единицах; "
        L"квантовые эффекты и химические реакции не рассчитываются.\n"
        L"Сценарий проигрывается по времени симуляции и хранится до закрытия.\n"
        L"Крестик закрывает панель; клавиша F2 позволяет вернуть её.\n"
        L"Бюджет памяти предупреждает о достижении порога и приостанавливает "
        L"симуляцию, но не задаёт жёсткий лимит памяти Windows.\n"
        L"Ctrl+Z отменяет последнее создание, удаление или перемещение.";
    const wchar_t* english_help =
        L"KEYBOARD SHORTCUTS\n"
        L"W A S D / arrows  Move the camera\n"
        L"Q / E  Move camera down / up (3D only)\n"
        L"Right mouse + drag  Rotate camera\n"
        L"Middle mouse + drag  Pan the view\n"
        L"Mouse wheel  Zoom\n"
        L"TIME slider  Simulation speed, 0.25x–4x\n"
        L"Home  Reset camera\n"
        L"F11  Full screen\n"
        L"F2  Show or hide panels\n"
        L"F1  Open this help\n"
        L"C  Place the selected atom\n"
        L"B  Create a bond between two atoms\n"
        L"Space  Start or pause simulation\n"
        L"[ / ]  Change selected atom charge\n"
        L"Shift + [ / ]  Change target temperature\n"
        L"Esc  Cancel atom placement or bond creation\n"
        L"2 / 3  Switch simulation dimensions\n"
        L"Ctrl+Z  Undo particle creation, deletion, or movement\n"
        L"\nTOOLS AND SETTINGS\n"
        L"SELECT / SPRING / FORCE  Choose an interaction mode\n"
        L"Left panel  Objects, thermodynamics, dynamics, lab, settings\n"
        L"Settings  Choose a visual style and interface language\n"
        L"Lab  Periodic table and starter experiments: gas, water, crystal\n"
        L"\nThe model uses classical dynamics in reduced units. Quantum effects "
        L"and chemical reactions are not calculated.";
    MessageBoxW(window, english_language ? english_help : russian_help,
        localized_text(L"Bonderium — Справка", L"Bonderium — Help"),
        MB_OK | MB_ICONINFORMATION);
}

void set_interaction_tool(HWND window, InteractionTool tool)
{
    if (molecule_dragging)
    {
        const std::size_t active_index = interacting_particle;
        molecule_dragging = false;
        interacting_particle = static_cast<std::size_t>(-1);
        if (active_index < simulation_engine.particles().size())
        {
            set_tracked_transient_force(active_index, Vec3{});
        }
        ReleaseCapture();
    }
    interaction_tool = tool;
    molecule_tool_active = false;
    bond_tool_active = false;
    wall_tool_active = false;
    molecular_tool = MolecularTool::select;
    square_lattice_dragging = false;
    square_lattice_for_scenario = false;
    pending_bond_molecule_id = 0;
    invalidate_simulation_ui(window, true);
}

void show_interaction_menu(HWND window)
{
    HMENU menu = CreatePopupMenu();
    if (menu == nullptr)
    {
        MessageBoxW(window, L"Unable to open molecule interaction tools.",
            L"Bonderium", MB_OK | MB_ICONERROR);
        return;
    }

    const bool menu_ready =
        AppendMenuW(menu, MF_STRING |
                (interaction_tool == InteractionTool::select ? MF_CHECKED : 0),
            menu_interaction_select, L"Select molecule") &&
        AppendMenuW(menu, MF_STRING |
                (interaction_tool == InteractionTool::spring_drag
                        ? MF_CHECKED : 0),
            menu_interaction_spring_drag,
            L"Spring drag (requires running simulation)") &&
        AppendMenuW(menu, MF_STRING |
                (interaction_tool == InteractionTool::directional_force
                        ? MF_CHECKED : 0),
            menu_interaction_directional_force,
            L"Directional force (hold and drag)");
    if (!menu_ready)
    {
        DestroyMenu(menu);
        MessageBoxW(window, L"Unable to build the interaction tools menu.",
            L"Bonderium", MB_OK | MB_ICONERROR);
        return;
    }

    RECT client_area{};
    GetClientRect(window, &client_area);
    const int interaction_row =
        workspace_page == WorkspacePage::dynamics ? 0 : 2;
    const RECT button =
        tools_panel_button_area(client_area, interaction_row);
    POINT menu_position{button.left, button.bottom};
    ClientToScreen(window, &menu_position);
    SetForegroundWindow(window);
    const UINT command = TrackPopupMenu(menu,
        TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON,
        menu_position.x, menu_position.y, 0, window, nullptr);
    DestroyMenu(menu);

    switch (command)
    {
    case menu_interaction_select:
        set_interaction_tool(window, InteractionTool::select);
        break;
    case menu_interaction_spring_drag:
        set_interaction_tool(window, InteractionTool::spring_drag);
        break;
    case menu_interaction_directional_force:
        set_interaction_tool(window, InteractionTool::directional_force);
        break;
    default:
        break;
    }
}

bool is_key_down(int key)
{
    return (GetAsyncKeyState(key) & 0x8000) != 0;
}

void start_camera_motion(HWND window)
{
    camera_state.last_motion_tick = GetTickCount64();
    SetTimer(window, camera_timer_id, motion_timer_interval_ms, nullptr);
}

void stop_camera_motion(HWND window)
{
    camera_state.velocity = Vec3{};
    camera_state.last_motion_tick = 0;
    KillTimer(window, camera_timer_id);
}

void set_molecule_tool(HWND window, bool active)
{
    molecule_tool_active = active;
    bond_tool_active = false;
    wall_tool_active = false;
    wall_dragging = false;
    molecular_tool = MolecularTool::select;
    square_lattice_dragging = false;
    square_lattice_for_scenario = false;
    lasso_dragging = false;
    lasso_points.clear();
    pending_bond_molecule_id = 0;
    pointer_over_scene = false;
    POINT cursor{};
    GetCursorPos(&cursor);
    ScreenToClient(window, &cursor);
    RECT client_area{};
    GetClientRect(window, &client_area);
    const RECT area = scene_area(client_area);
    const bool over_scene = active && PtInRect(&area, cursor);
    SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(over_scene ? 32515 : 32512)));
    if (toolbar_visible)
    {
        const RECT button_area = molecule_tool_area(client_area);
        InvalidateRect(window, &button_area, FALSE);
        const RECT simulation_button = simulation_tool_area(client_area);
        InvalidateRect(window, &simulation_button, FALSE);
    }
    if (footer_visible)
    {
        const RECT footer = footer_area(client_area);
        InvalidateRect(window, &footer, FALSE);
    }
    if (over_scene)
    {
        InvalidateRect(window, &area, FALSE);
    }
}

void set_bond_tool(HWND window, bool active)
{
    bond_tool_active = active;
    wall_tool_active = false;
    wall_dragging = false;
    pending_bond_molecule_id = 0;
    molecule_tool_active = false;
    molecular_tool = MolecularTool::select;
    square_lattice_dragging = false;
    square_lattice_for_scenario = false;
    pointer_over_scene = false;
    SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)));
    invalidate_simulation_ui(window, true);
}

void stop_molecule_interaction(HWND window);
void stop_scenario(HWND window);

void set_simulation_running(HWND window, bool running)
{
    if (running && simulation_engine.particles().empty())
    {
        MessageBoxW(window,
            L"Place at least one molecule before starting the simulation.",
            L"Bonderium — Experimental molecular dynamics",
            MB_OK | MB_ICONINFORMATION);
        return;
    }

    if (!running && molecule_dragging)
    {
        stop_molecule_interaction(window);
    }
    if (!running)
    {
        stop_scenario(window);
        if (simulation_worker_handle != nullptr)
        {
            simulation_worker_discard_result = true;
        }
    }
    simulation_running = running;
    simulation_time_accumulator = 0.0;
    last_simulation_tick = GetTickCount64();
    if (simulation_running || simulation_worker_handle != nullptr)
    {
        SetTimer(window, simulation_timer_id,
            simulation_timer_interval_ms, nullptr);
    }
    else
    {
        KillTimer(window, simulation_timer_id);
    }

    invalidate_simulation_ui(window, true);
}

void save_project_dialog(HWND owner)
{
    std::array<wchar_t, 32768> selected_path{};
    constexpr wchar_t file_filter[] =
        L"Bonderium project (*.bond)\0*.bond\0All files (*.*)\0*.*\0\0";
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = owner;
    dialog.lpstrFilter = file_filter;
    dialog.lpstrFile = selected_path.data();
    dialog.nMaxFile = static_cast<DWORD>(selected_path.size());
    dialog.lpstrDefExt = L"bond";
    dialog.Flags = OFN_EXPLORER | OFN_PATHMUSTEXIST | OFN_OVERWRITEPROMPT |
        OFN_NOCHANGEDIR;
    if (!GetSaveFileNameW(&dialog))
    {
        const DWORD error = CommDlgExtendedError();
        if (error != 0)
        {
            MessageBoxW(owner,
                L"The project save dialog could not be opened.",
                L"Save project", MB_OK | MB_ICONERROR);
        }
        return;
    }

    const std::filesystem::path destination(selected_path.data());
    std::wstring temporary_name = destination.native() + L".tmp." +
        std::to_wstring(GetCurrentProcessId()) + L"." +
        std::to_wstring(GetTickCount64());
    HANDLE temporary_handle = CreateFileW(temporary_name.c_str(),
        GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL,
        nullptr);
    if (temporary_handle == INVALID_HANDLE_VALUE)
    {
        MessageBoxW(owner, L"Could not create a temporary project file.",
            L"Save project", MB_OK | MB_ICONERROR);
        return;
    }
    CloseHandle(temporary_handle);

    std::string error;
    bool saved = false;
    {
        std::ofstream output(std::filesystem::path(temporary_name),
            std::ios::binary | std::ios::trunc);
        if (output && project_file::save(output, simulation_engine, error))
        {
            output.close();
            saved = static_cast<bool>(output);
        }
        else if (error.empty())
        {
            error = "Could not open the temporary project file for writing.";
        }
    }
    if (!saved || !MoveFileExW(temporary_name.c_str(),
            destination.c_str(),
            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
    {
        DeleteFileW(temporary_name.c_str());
        if (error.empty())
        {
            error = "Could not replace the selected project file.";
        }
        const std::wstring message(error.begin(), error.end());
        MessageBoxW(owner, message.c_str(),
            L"Save project failed", MB_OK | MB_ICONERROR);
    }
}

void open_project_dialog(HWND owner)
{
    std::array<wchar_t, 32768> selected_path{};
    constexpr wchar_t file_filter[] =
        L"Bonderium project (*.bond)\0*.bond\0All files (*.*)\0*.*\0\0";
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = owner;
    dialog.lpstrFilter = file_filter;
    dialog.lpstrFile = selected_path.data();
    dialog.nMaxFile = static_cast<DWORD>(selected_path.size());
    dialog.lpstrDefExt = L"bond";
    dialog.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST |
        OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&dialog))
    {
        const DWORD error = CommDlgExtendedError();
        if (error != 0)
        {
            MessageBoxW(owner,
                L"The project open dialog could not be opened.",
                L"Open project", MB_OK | MB_ICONERROR);
        }
        return;
    }

    simulation::Engine loaded;
    std::string error;
    std::ifstream input(std::filesystem::path(selected_path.data()),
        std::ios::binary);
    if (!input || !project_file::load(input, loaded, error))
    {
        if (error.empty())
        {
            error = "Could not open the selected project file.";
        }
        const std::wstring message(error.begin(), error.end());
        MessageBoxW(owner, message.c_str(),
            L"Open project failed", MB_OK | MB_ICONERROR);
        return;
    }
    if (MessageBoxW(owner,
            L"Opening this project replaces the current system. Continue?",
            L"Open project", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
    {
        return;
    }

    set_simulation_running(owner, false);
    undo_history.clear();
    simulation_engine = std::move(loaded);
    scenario_steps.clear();
    selected_particles.clear();
    selected_molecule_id = 0;
    pending_bond_molecule_id = 0;
    molecule_tool_active = false;
    bond_tool_active = false;
    wall_tool_active = false;
    wall_dragging = false;
    lasso_dragging = false;
    lasso_points.clear();
    molecular_tool = MolecularTool::select;
    chart_particle_indices.clear();
    chart_samples.clear();
    chart_next_sample = 0;
    chart_sample_count = 0;
    chart_last_recorded_step = 0;
    chart_selection_initialized = false;
    particle_trails.clear();
    telemetry.simulation_sample_started_at = 0;
    telemetry.last_simulation_step_sample = 0;
    telemetry.simulation_steps_per_second = 0.0;
    telemetry.simulation_step_time_ms = 0.0;
    saved_3d_camera = false;
    stop_camera_motion(owner);
    if (simulation_engine.config().two_dimensional)
    {
        camera_state.target.z = 0.0;
        camera_state.yaw = -pi / 2.0;
        camera_state.pitch = 1.52;
        molecule_placement_height = 0.0;
    }
    else
    {
        camera_state.yaw = -pi / 4.0;
        camera_state.pitch = pi / 3.0;
        molecule_placement_height =
            element_display_radius(selected_element_number);
    }
    invalidate_simulation_ui(owner, true);
    if (chart_window != nullptr)
    {
        InvalidateRect(chart_window, nullptr, FALSE);
    }
}

Vec3 limit_interaction_force(Vec3 force)
{
    const double magnitude_squared = dot(force, force);
    const double maximum_squared =
        maximum_interaction_force * maximum_interaction_force;
    if (magnitude_squared > maximum_squared)
    {
        return force * (maximum_interaction_force /
            std::sqrt(magnitude_squared));
    }
    return force;
}

bool update_interaction_force(HWND window, bool update_arrow)
{
    if (!molecule_dragging ||
        interacting_particle >= simulation_engine.particles().size())
    {
        return true;
    }

    const auto& particle =
        simulation_engine.particles()[interacting_particle];
    Vec3 force{};
    RECT client_area{};
    GetClientRect(window, &client_area);
    if (interaction_tool == InteractionTool::spring_drag)
    {
        Vec3 cursor_position{};
        if (screen_to_plane(client_area, pointer_position,
                particle.position.z, cursor_position))
        {
            const Vec3 target = cursor_position + molecule_drag_offset;
            const Vec3 displacement = target - particle.position;
            const double damping =
                2.0 * std::sqrt(spring_drag_stiffness * particle.mass);
            force = displacement * spring_drag_stiffness -
                particle.velocity * damping;
        }
    }
    else if (interaction_tool == InteractionTool::directional_force)
    {
        Vec3 start_position{};
        Vec3 current_position{};
        if (screen_to_plane(client_area, force_drag_start_position,
                particle.position.z, start_position) &&
            screen_to_plane(client_area, pointer_position,
                particle.position.z, current_position))
        {
            force = (current_position - start_position) *
                directional_force_scale;
        }
    }

    force = limit_interaction_force(force);
    if (!set_tracked_transient_force(interacting_particle, force))
    {
        MessageBoxW(window, L"Unable to apply the interaction force.",
            L"Simulation error", MB_OK | MB_ICONERROR);
        return false;
    }
    if (update_arrow)
    {
        cache_force_arrow(particle.position, force);
    }
    return true;
}

void stop_molecule_interaction(HWND window)
{
    const std::size_t active_index = interacting_particle;
    molecule_dragging = false;
    interacting_particle = static_cast<std::size_t>(-1);
    cached_force_arrow.visible = false;
    if (active_index < simulation_engine.particles().size() &&
        !set_tracked_transient_force(active_index, Vec3{}))
    {
        MessageBoxW(window, L"Unable to release the applied molecule force.",
            L"Simulation error", MB_OK | MB_ICONERROR);
    }
    invalidate_simulation_ui(window, true);
}

std::vector<std::size_t> current_selection()
{
    if (!selected_particles.empty())
    {
        return selected_particles;
    }
    if (selected_molecule_id > 0 &&
        selected_molecule_id <= simulation_engine.particles().size())
    {
        return {static_cast<std::size_t>(selected_molecule_id - 1)};
    }
    return {};
}

void capture_chart_particle_selection()
{
    chart_particle_indices.clear();
    const std::vector<std::size_t> selection = current_selection();
    for (const std::size_t index : selection)
    {
        if (index < simulation_engine.particles().size() &&
            chart_particle_indices.size() < maximum_chart_particles)
        {
            chart_particle_indices.push_back(index);
        }
    }
    if (chart_particle_indices.empty())
    {
        const auto& particles = simulation_engine.particles();
        for (std::size_t index = 0;
            index < particles.size() &&
                chart_particle_indices.size() < maximum_chart_particles;
            ++index)
        {
            chart_particle_indices.push_back(index);
        }
    }
    chart_selection_initialized = true;
}

double sample_particle_quantity(const ChartSample& sample,
    std::size_t particle_slot, std::size_t quantity)
{
    if (quantity == 0)
    {
        return sample.particle_values[particle_slot][0];
    }
    if (quantity >= 2 && quantity <= 8)
    {
        return sample.particle_values[particle_slot][quantity - 1];
    }
    return 0.0;
}

double chart_sample_value(std::size_t sample_index,
    std::size_t particle_slot, std::size_t quantity)
{
    if (sample_index >= chart_sample_count || chart_samples.empty())
    {
        return 0.0;
    }
    const std::size_t oldest =
        (chart_next_sample + chart_sample_capacity - chart_sample_count) %
        chart_sample_capacity;
    const std::size_t ring_index =
        (oldest + sample_index) % chart_sample_capacity;
    const ChartSample& sample = chart_samples[ring_index];
    if (quantity == 1)
    {
        if (sample_index == 0)
        {
            return 0.0;
        }
        const std::size_t previous_index =
            (ring_index + chart_sample_capacity - 1) % chart_sample_capacity;
        const ChartSample& previous = chart_samples[previous_index];
        const double elapsed = sample.time - previous.time;
        return elapsed > 0.0
            ? (sample.particle_values[particle_slot][0] -
                previous.particle_values[particle_slot][0]) / elapsed
            : 0.0;
    }
    if (quantity >= 9)
    {
        return sample.system_values[quantity - 9];
    }
    return sample_particle_quantity(sample, particle_slot, quantity);
}

void record_particle_trails()
{
    const auto& metrics = simulation_engine.metrics();
    const auto& particles = simulation_engine.particles();
    const std::size_t particle_count = particles.size();

    if (!particle_trails.enabled())
    {
        particle_trails.sync_particle_count(particle_count);
        return;
    }
    if (metrics.steps % ui::ParticleTrailSystem::record_stride != 0)
    {
        particle_trails.sync_particle_count(particle_count);
        return;
    }

    static std::vector<float> positions;
    positions.resize(particle_count * 3);
    for (std::size_t index = 0; index < particle_count; ++index)
    {
        const Vec3& position = particles[index].position;
        positions[index * 3 + 0] = static_cast<float>(position.x);
        positions[index * 3 + 1] = static_cast<float>(position.y);
        positions[index * 3 + 2] = static_cast<float>(position.z);
    }

    std::vector<std::size_t> selection = current_selection();
    if (selection.size() > ui::ParticleTrailSystem::maximum_trails)
    {
        selection.resize(ui::ParticleTrailSystem::maximum_trails);
    }
    particle_trails.record(metrics.steps, positions.data(), particle_count,
        selection.data(), selection.size());
}

void record_chart_sample()
{
    if (chart_window == nullptr || !chart_recording ||
        chart_samples.size() != chart_sample_capacity ||
        simulation_engine.metrics().steps % chart_sample_step_stride != 0 ||
        chart_last_recorded_step == simulation_engine.metrics().steps)
    {
        return;
    }

    ChartSample sample;
    const auto& metrics = simulation_engine.metrics();
    const double time_step = simulation_engine.config().time_step;
    sample.time = static_cast<double>(metrics.steps) * time_step;
    sample.system_values = {
        metrics.kinetic_energy,
        metrics.potential_energy,
        metrics.total_energy,
        metrics.temperature,
        metrics.pressure};
    const auto& particles = simulation_engine.particles();
    for (std::size_t slot = 0;
        slot < chart_particle_indices.size() &&
            slot < maximum_chart_particles;
        ++slot)
    {
        const std::size_t index = chart_particle_indices[slot];
        if (index >= particles.size())
        {
            continue;
        }
        const simulation::Particle& particle = particles[index];
        const double speed = std::sqrt(dot(particle.velocity, particle.velocity));
        sample.particle_values[slot] = {
            speed,
            particle.position.x,
            particle.position.y,
            particle.position.z,
            particle.velocity.x,
            particle.velocity.y,
            particle.velocity.z,
            particle.charge};
    }

    chart_samples[chart_next_sample] = sample;
    chart_next_sample = (chart_next_sample + 1) % chart_sample_capacity;
    chart_sample_count = (std::min)(chart_sample_count + 1,
        chart_sample_capacity);
    chart_last_recorded_step = metrics.steps;
    InvalidateRect(chart_window, nullptr, FALSE);
}

constexpr std::size_t chart_quantity_count = 14;
const wchar_t* chart_quantity_labels[chart_quantity_count]{
    L"Скорость", L"Изменение скорости", L"Положение X",
    L"Положение Y", L"Положение Z", L"Скорость Vx",
    L"Скорость Vy", L"Скорость Vz", L"Заряд",
    L"Кинетическая энергия", L"Потенциальная энергия",
    L"Полная энергия", L"Температура", L"Давление"};

void draw_chart_window(HDC context, const RECT& client_area)
{
    fill_rectangle(context, client_area, canvas_color);
    const RECT toolbar{0, 0, client_area.right, 68};
    fill_rectangle(context, toolbar, toolbar_color);
    draw_line(context, 0, toolbar.bottom - 1,
        client_area.right, toolbar.bottom - 1, border_color);
    draw_text(context, L"Показатель",
        RECT{16, 8, 86, 30}, muted_text_color, small_font);
    const RECT quantity_button{16, 33, 226, 59};
    const RECT mode_button{238, 33, 374, 59};
    const RECT record_button{386, 33, 520, 59};
    const RECT clear_button{532, 33, 626, 59};
    const RECT selection_button{638, 33, 782, 59};
    const auto draw_button = [context](const RECT& area,
                                  const wchar_t* label, bool active) {
        fill_rectangle(context, area,
            active ? active_surface_color : surface_color);
        draw_button_chrome(context, area, active, false);
        draw_text(context, label, area,
            active ? x_axis_color : primary_text_color,
            small_font, DT_CENTER);
    };
    draw_button(quantity_button, chart_quantity_labels[chart_quantity], false);
    draw_button(mode_button,
        chart_quantity >= 9 ? L"Система" :
            chart_difference_mode ? L"Разность" : L"Отдельные",
        chart_quantity >= 9);
    draw_button(record_button,
        chart_recording ? L"Запись: ВКЛ" : L"Запись: ВЫКЛ",
        chart_recording);
    draw_button(clear_button, L"Очистить", false);
    draw_button(selection_button, L"Обновить выбор", false);

    wchar_t status[96]{};
    std::swprintf(status, std::size(status),
        L"Записей: %llu / %llu    Молекул: %llu",
        static_cast<unsigned long long>(chart_sample_count),
        static_cast<unsigned long long>(chart_sample_capacity),
        static_cast<unsigned long long>(chart_particle_indices.size()));
    draw_text(context, status,
        RECT{800, 28, client_area.right - 16, 58},
        muted_text_color, small_font, DT_RIGHT);

    RECT plot{82, 94, client_area.right - 28, client_area.bottom - 66};
    if (plot.right - plot.left < 100 || plot.bottom - plot.top < 100)
    {
        return;
    }
    fill_rectangle(context, plot, canvas_color);
    constexpr int horizontal_divisions = 5;
    for (int index = 0; index <= horizontal_divisions; ++index)
    {
        const int y = plot.top + (plot.bottom - plot.top) * index /
            horizontal_divisions;
        draw_line(context, plot.left, y, plot.right, y, border_color);
    }
    draw_line(context, plot.left, plot.top, plot.left, plot.bottom,
        border_color);
    draw_line(context, plot.left, plot.bottom, plot.right, plot.bottom,
        border_color);
    draw_text(context, chart_quantity_labels[chart_quantity],
        RECT{16, plot.top, 78, plot.top + 30},
        x_axis_color, small_font, DT_RIGHT);
    if (chart_sample_count == 0)
    {
        draw_text(context, chart_recording
                ? L"Запустите симуляцию, чтобы начать запись графика."
                : L"Включите запись и запустите симуляцию.",
            RECT{plot.left + 12, plot.top + 12,
                plot.right - 12, plot.bottom - 12},
            muted_text_color, status_font, DT_CENTER);
        return;
    }

    const std::size_t oldest =
        (chart_next_sample + chart_sample_capacity - chart_sample_count) %
        chart_sample_capacity;
    const double first_time = chart_samples[oldest].time;
    const double last_time = chart_samples[
        (chart_next_sample + chart_sample_capacity - 1) %
        chart_sample_capacity].time;
    const double time_range = (std::max)(last_time - first_time, 1e-9);

    struct ChartLine
    {
        std::size_t first_slot = 0;
        std::size_t second_slot = 0;
        COLORREF color = x_axis_color;
        wchar_t label[40]{};
    };
    ChartLine lines[maximum_chart_particles]{};
    std::size_t line_count = 0;
    const bool system_quantity = chart_quantity >= 9;
    if (system_quantity)
    {
        lines[0].color = x_axis_color;
        std::swprintf(lines[0].label, std::size(lines[0].label), L"Система");
        line_count = 1;
    }
    else if (chart_difference_mode)
    {
        for (std::size_t slot = 1;
            slot < chart_particle_indices.size() &&
                line_count < maximum_chart_particles;
            ++slot)
        {
            lines[line_count].first_slot = 0;
            lines[line_count].second_slot = slot;
            lines[line_count].color = static_cast<COLORREF>(
                RGB(160 + (slot * 17) % 80, 132 + (slot * 29) % 100,
                    190 + (slot * 11) % 60));
            std::swprintf(lines[line_count].label,
                std::size(lines[line_count].label), L"#%llu − #%llu",
                static_cast<unsigned long long>(
                    chart_particle_indices[0] + 1),
                static_cast<unsigned long long>(
                    chart_particle_indices[slot] + 1));
            ++line_count;
        }
    }
    else
    {
        for (std::size_t slot = 0;
            slot < chart_particle_indices.size() &&
                line_count < maximum_chart_particles;
            ++slot)
        {
            lines[line_count].first_slot = slot;
            lines[line_count].color = static_cast<COLORREF>(
                RGB(69 + (slot * 37) % 150, 132 + (slot * 23) % 100,
                    150 + (slot * 17) % 100));
            std::swprintf(lines[line_count].label,
                std::size(lines[line_count].label), L"Молекула #%llu",
                static_cast<unsigned long long>(
                    chart_particle_indices[slot] + 1));
            ++line_count;
        }
    }

    if (line_count == 0)
    {
        draw_text(context,
            L"Для графика разности выберите минимум две молекулы.",
            RECT{plot.left + 12, plot.top + 12,
                plot.right - 12, plot.bottom - 12},
            muted_text_color, status_font, DT_CENTER);
        return;
    }

    double minimum = 0.0;
    double maximum = 0.0;
    bool has_value = false;
    for (std::size_t sample_index = 0;
        sample_index < chart_sample_count;
        ++sample_index)
    {
        for (std::size_t line_index = 0; line_index < line_count;
            ++line_index)
        {
            double value = chart_sample_value(sample_index,
                lines[line_index].first_slot, chart_quantity);
            if (chart_difference_mode && !system_quantity)
            {
                value -= chart_sample_value(sample_index,
                    lines[line_index].second_slot, chart_quantity);
            }
            if (!has_value)
            {
                minimum = maximum = value;
                has_value = true;
            }
            else
            {
                minimum = (std::min)(minimum, value);
                maximum = (std::max)(maximum, value);
            }
        }
    }
    const double value_range = (std::max)(maximum - minimum, 1e-9);
    const double vertical_margin = value_range * 0.08;
    minimum -= vertical_margin;
    maximum += vertical_margin;
    const double adjusted_range = maximum - minimum;
    wchar_t axis_value[32]{};
    for (int index = 0; index <= horizontal_divisions; ++index)
    {
        const double value = maximum -
            adjusted_range * static_cast<double>(index) /
                horizontal_divisions;
        std::swprintf(axis_value, std::size(axis_value), L"%.3g", value);
        const int y = plot.top + (plot.bottom - plot.top) * index /
            horizontal_divisions;
        draw_text(context, axis_value,
            RECT{4, y - 8, plot.left - 8, y + 8},
            muted_text_color, small_font, DT_RIGHT);
    }
    for (std::size_t line_index = 0; line_index < line_count; ++line_index)
    {
        HPEN pen = CreatePen(PS_SOLID, 2, lines[line_index].color);
        HPEN previous_pen = static_cast<HPEN>(SelectObject(context, pen));
        bool previous_valid = false;
        for (std::size_t sample_index = 0;
            sample_index < chart_sample_count;
            ++sample_index)
        {
            const std::size_t ring_index =
                (oldest + sample_index) % chart_sample_capacity;
            const ChartSample& sample = chart_samples[ring_index];
            double value = chart_sample_value(sample_index,
                lines[line_index].first_slot, chart_quantity);
            if (chart_difference_mode && !system_quantity)
            {
                value -= chart_sample_value(sample_index,
                    lines[line_index].second_slot, chart_quantity);
            }
            if (!std::isfinite(value))
            {
                previous_valid = false;
                continue;
            }
            const int x = plot.left + static_cast<int>(
                (sample.time - first_time) / time_range *
                (plot.right - plot.left));
            const int y = plot.bottom - static_cast<int>(
                (value - minimum) / adjusted_range *
                (plot.bottom - plot.top));
            if (previous_valid)
            {
                LineTo(context, x, y);
            }
            else
            {
                MoveToEx(context, x, y, nullptr);
            }
            previous_valid = true;
        }
        SelectObject(context, previous_pen);
        DeleteObject(pen);
    }

    int legend_left = plot.left + 12;
    for (std::size_t index = 0; index < line_count; ++index)
    {
        draw_line(context, legend_left, client_area.bottom - 38,
            legend_left + 22, client_area.bottom - 38,
            lines[index].color, 2);
        draw_text(context, lines[index].label,
            RECT{legend_left + 28, client_area.bottom - 49,
                legend_left + 150, client_area.bottom - 27},
            primary_text_color, small_font);
        legend_left += 165;
        if (legend_left + 160 > client_area.right)
        {
            break;
        }
    }
    wchar_t time_label[64]{};
    std::swprintf(time_label, std::size(time_label),
        L"Время симуляции: %.4f – %.4f", first_time, last_time);
    draw_text(context, time_label,
        RECT{plot.left, client_area.bottom - 26,
            plot.right, client_area.bottom - 6},
        muted_text_color, small_font, DT_RIGHT);
}

LRESULT CALLBACK chart_window_procedure(
    HWND window, UINT message, WPARAM w_param, LPARAM l_param)
{
    if (message == WM_ERASEBKGND)
    {
        return 1;
    }
    if (message == WM_PAINT)
    {
        PAINTSTRUCT paint{};
        HDC context = BeginPaint(window, &paint);
        RECT client_area{};
        GetClientRect(window, &client_area);
        draw_chart_window(context, client_area);
        EndPaint(window, &paint);
        return 0;
    }
    if (message == WM_LBUTTONDOWN)
    {
        const int x = static_cast<short>(LOWORD(l_param));
        const int y = static_cast<short>(HIWORD(l_param));
        RECT client_area{};
        GetClientRect(window, &client_area);
        if (y >= 33 && y <= 59)
        {
            if (x >= 16 && x < 226)
            {
                chart_quantity =
                    (chart_quantity + 1) % chart_quantity_count;
            }
            else if (x >= 238 && x < 374)
            {
                if (chart_quantity < 9)
                {
                    chart_difference_mode = !chart_difference_mode;
                }
            }
            else if (x >= 386 && x < 520)
            {
                chart_recording = !chart_recording;
            }
            else if (x >= 532 && x < 626)
            {
                chart_sample_count = 0;
                chart_next_sample = 0;
                chart_last_recorded_step = 0;
            }
            else if (x >= 638 && x < 782)
            {
                capture_chart_particle_selection();
                chart_sample_count = 0;
                chart_next_sample = 0;
                chart_last_recorded_step = 0;
            }
            InvalidateRect(window, nullptr, FALSE);
        }
        return 0;
    }
    if (message == WM_GETMINMAXINFO)
    {
        auto* limits = reinterpret_cast<MINMAXINFO*>(l_param);
        limits->ptMinTrackSize.x = 850;
        limits->ptMinTrackSize.y = 420;
        return 0;
    }
    if (message == WM_CLOSE)
    {
        chart_recording = false;
        DestroyWindow(window);
        return 0;
    }
    if (message == WM_DESTROY && chart_window == window)
    {
        chart_window = nullptr;
        chart_recording = false;
        return 0;
    }
    return DefWindowProcW(window, message, w_param, l_param);
}

RECT element_table_cell_area(const RECT& client, int row, int column)
{
    constexpr int cell_width = 48;
    constexpr int cell_height = 44;
    constexpr int gap = 4;
    constexpr int step_x = cell_width + gap;
    constexpr int step_y = cell_height + 6;
    const int table_width = 18 * cell_width + 17 * gap;
    const int left = (static_cast<int>(client.right) - table_width) / 2;
    const int top = 88;
    return RECT{left + column * step_x, top + row * step_y,
        left + column * step_x + cell_width,
        top + row * step_y + cell_height};
}

bool element_matches_search(const elements::Element& element,
    const wchar_t* search_text)
{
    if (search_text == nullptr || search_text[0] == L'\0')
    {
        return true;
    }
    std::wstring query(search_text);
    std::wstring name(english_language
        ? elements::english_name(element.atomic_number) : element.name);
    std::wstring symbol(element.symbol);
    CharLowerBuffW(&query[0], static_cast<DWORD>(query.size()));
    CharLowerBuffW(&name[0], static_cast<DWORD>(name.size()));
    CharLowerBuffW(&symbol[0], static_cast<DWORD>(symbol.size()));
    wchar_t number[8]{};
    std::swprintf(number, std::size(number), L"%d", element.atomic_number);
    return name.find(query) != std::wstring::npos ||
        symbol.find(query) != std::wstring::npos ||
        query == number;
}

void accept_periodic_table_selection(HWND window)
{
    selected_element_number = highlighted_element_number;
    if (!simulation_engine.config().two_dimensional)
    {
        molecule_placement_height = element_display_radius(
            selected_element_number);
    }
    if (element_table_window == window)
    {
        DestroyWindow(window);
    }
    if (main_window != nullptr)
    {
        InvalidateRect(main_window, nullptr, FALSE);
    }
    if (detached_interface_window != nullptr)
    {
        InvalidateRect(detached_interface_window, nullptr, FALSE);
    }
}

LRESULT CALLBACK element_table_window_procedure(
    HWND window, UINT message, WPARAM w_param, LPARAM l_param)
{
    if (message == WM_ERASEBKGND)
    {
        return 1;
    }
    if (message == WM_CREATE)
    {
        element_search_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
            24, 18, 320, 28, window, nullptr,
            GetModuleHandleW(nullptr), nullptr);
        if (element_search_edit == nullptr)
        {
            MessageBoxW(window, L"Не удалось создать поле поиска элементов.",
                L"Таблица элементов", MB_OK | MB_ICONERROR);
            return -1;
        }
        element_search_background = CreateSolidBrush(surface_color);
        if (element_search_background == nullptr)
        {
            DestroyWindow(element_search_edit);
            element_search_edit = nullptr;
            MessageBoxW(window, L"Не удалось оформить поле поиска элементов.",
                L"Таблица элементов", MB_OK | MB_ICONERROR);
            return -1;
        }
        SendMessageW(element_search_edit, WM_SETFONT,
            reinterpret_cast<WPARAM>(small_font), TRUE);
        return 0;
    }
    if (message == WM_CTLCOLOREDIT)
    {
        SetTextColor(reinterpret_cast<HDC>(w_param), primary_text_color);
        SetBkColor(reinterpret_cast<HDC>(w_param), surface_color);
        return reinterpret_cast<LRESULT>(element_search_background);
    }
    if (message == WM_SIZE)
    {
        if (element_search_edit != nullptr)
        {
            SetWindowPos(element_search_edit, nullptr, 24, 18, 320, 28,
                SWP_NOZORDER | SWP_NOACTIVATE);
        }
        InvalidateRect(window, nullptr, FALSE);
        return 0;
    }
    if (message == WM_GETMINMAXINFO)
    {
        auto* limits = reinterpret_cast<MINMAXINFO*>(l_param);
        limits->ptMinTrackSize.x = 1000;
        limits->ptMinTrackSize.y = 730;
        return 0;
    }
    if (message == WM_COMMAND && HIWORD(w_param) == EN_CHANGE)
    {
        InvalidateRect(window, nullptr, FALSE);
        return 0;
    }
    if (message == WM_LBUTTONDBLCLK || message == WM_LBUTTONDOWN)
    {
        const POINT point{
            static_cast<short>(LOWORD(l_param)),
            static_cast<short>(HIWORD(l_param))};
        RECT client{};
        GetClientRect(window, &client);
        const RECT use_button{client.right - 190, client.bottom - 58,
            client.right - 24, client.bottom - 18};
        if (PtInRect(&use_button, point))
        {
            accept_periodic_table_selection(window);
            return 0;
        }
        wchar_t query[64]{};
        if (element_search_edit != nullptr)
        {
            GetWindowTextW(element_search_edit, query,
                static_cast<int>(std::size(query)));
        }
        for (const elements::Element& element : elements::all())
        {
            if (!element_matches_search(element, query))
            {
                continue;
            }
            const elements::Position grid =
                elements::table_position(element.atomic_number);
            const RECT cell = element_table_cell_area(
                client, grid.row, grid.column);
            if (PtInRect(&cell, point))
            {
                highlighted_element_number = element.atomic_number;
                if (message == WM_LBUTTONDBLCLK)
                {
                    accept_periodic_table_selection(window);
                }
                else
                {
                    InvalidateRect(window, nullptr, FALSE);
                }
                return 0;
            }
        }
        return 0;
    }
    if (message == WM_PAINT)
    {
        PAINTSTRUCT paint{};
        HDC context = BeginPaint(window, &paint);
        RECT client{};
        GetClientRect(window, &client);
        fill_rectangle(context, client, canvas_color);
        wchar_t query[64]{};
        if (element_search_edit != nullptr)
        {
            GetWindowTextW(element_search_edit, query,
                static_cast<int>(std::size(query)));
        }
        draw_text(context, L"118 ЭЛЕМЕНТОВ · ПОИСК ПО НАЗВАНИЮ, СИМВОЛУ И НОМЕРУ",
            RECT{360, 18, client.right - 24, 46},
            muted_text_color, small_font);
        draw_text(context, L"ПЕРИОДИЧЕСКАЯ ТАБЛИЦА",
            RECT{24, 54, client.right - 24, 78},
            primary_text_color, button_font);
        for (const elements::Element& element : elements::all())
        {
            if (!element_matches_search(element, query))
            {
                continue;
            }
            const elements::Position grid =
                elements::table_position(element.atomic_number);
            const RECT cell = element_table_cell_area(
                client, grid.row, grid.column);
            const bool active =
                highlighted_element_number == element.atomic_number;
            fill_rectangle(context, cell,
                active ? active_surface_color : surface_color);
            draw_line(context, cell.left, cell.top, cell.right, cell.top,
                active ? x_axis_color : border_color, active ? 2 : 1);
            draw_line(context, cell.left, cell.bottom - 1,
                cell.right, cell.bottom - 1, border_color);
            draw_line(context, cell.left, cell.top, cell.left,
                cell.bottom, border_color);
            draw_line(context, cell.right - 1, cell.top,
                cell.right - 1, cell.bottom, border_color);
            const COLORREF color = element_color(element.atomic_number);
            wchar_t number[8]{};
            std::swprintf(number, std::size(number), L"%d",
                element.atomic_number);
            draw_text(context, number,
                RECT{cell.left + 3, cell.top + 2,
                    cell.right - 3, cell.top + 13},
                muted_text_color, small_font);
            draw_text(context, element.symbol,
                RECT{cell.left + 2, cell.top + 13,
                    cell.right - 2, cell.bottom - 2},
                color, button_font, DT_CENTER);
        }

        const elements::Element* selected =
            elements::find(highlighted_element_number);
        if (selected != nullptr)
        {
            const int detail_top = 568;
            fill_rectangle(context,
                RECT{24, detail_top, client.right - 24,
                    client.bottom - 70}, toolbar_color);
            draw_text(context, selected->symbol,
                RECT{40, detail_top + 10, 112, detail_top + 70},
                element_color(selected->atomic_number), title_font, DT_CENTER);
            wchar_t title[128]{};
            std::swprintf(title, std::size(title), L"%d · %s",
                selected->atomic_number,
                english_language
                    ? elements::english_name(selected->atomic_number)
                    : selected->name);
            draw_text(context, title,
                RECT{132, detail_top + 8, client.right - 210, detail_top + 32},
                primary_text_color, button_font);
            wchar_t properties[192]{};
            std::swprintf(properties, std::size(properties),
                localized_text(
                    L"Масса: %.5g а.е.м.     Ковалентный радиус: %.0f пм     %s",
                    L"Mass: %.5g amu     Covalent radius: %.0f pm     %s"),
                selected->atomic_mass, selected->covalent_radius_pm,
                english_language
                    ? elements::english_category_name(selected->category)
                    : elements::category_name(selected->category));
            draw_text(context, properties,
                RECT{132, detail_top + 36, client.right - 210,
                    detail_top + 64},
                muted_text_color, small_font);
        }
        const RECT use_button{client.right - 190, client.bottom - 58,
            client.right - 24, client.bottom - 18};
        fill_rectangle(context, use_button, active_surface_color);
        draw_text(context,
            localized_text(L"ИСПОЛЬЗОВАТЬ", L"USE ELEMENT"),
            RECT{use_button.left, use_button.top,
                use_button.right, use_button.bottom},
            x_axis_color, button_font, DT_CENTER);
        draw_text(context,
            localized_text(
                L"Классическая модель: параметры взаимодействия приближённые",
                L"Classical model: interaction parameters are approximate"),
            RECT{24, client.bottom - 56, client.right - 210,
                client.bottom - 20},
            muted_text_color, small_font);
        EndPaint(window, &paint);
        return 0;
    }
    if (message == WM_CLOSE)
    {
        DestroyWindow(window);
        return 0;
    }
    if (message == WM_DESTROY)
    {
        if (element_table_window == window)
        {
            element_table_window = nullptr;
            element_search_edit = nullptr;
            if (element_search_background != nullptr)
            {
                DeleteObject(element_search_background);
                element_search_background = nullptr;
            }
        }
        return 0;
    }
    return DefWindowProcW(window, message, w_param, l_param);
}

void show_periodic_table(HWND owner)
{
    if (element_table_window != nullptr)
    {
        ShowWindow(element_table_window, SW_SHOW);
        SetForegroundWindow(element_table_window);
        return;
    }
    static bool class_registered = false;
    if (!class_registered)
    {
        WNDCLASSEXW window_class{};
        window_class.cbSize = sizeof(window_class);
        window_class.style = CS_DBLCLKS;
        window_class.lpfnWndProc = element_table_window_procedure;
        window_class.hInstance = GetModuleHandleW(nullptr);
        window_class.hCursor =
            LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        window_class.hbrBackground = nullptr;
        window_class.lpszClassName = element_table_window_class_name;
        if (RegisterClassExW(&window_class) == 0 &&
            GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        {
            MessageBoxW(owner, L"Не удалось зарегистрировать таблицу элементов.",
                L"Таблица элементов", MB_OK | MB_ICONERROR);
            return;
        }
        class_registered = true;
    }
    highlighted_element_number = selected_element_number;
    RECT owner_rect{};
    GetWindowRect(owner, &owner_rect);
    element_table_window = CreateWindowExW(WS_EX_TOOLWINDOW,
        element_table_window_class_name,
        localized_text(L"Bonderium — периодическая таблица",
            L"Bonderium — Periodic Table"),
        WS_OVERLAPPEDWINDOW, owner_rect.left + 40, owner_rect.top + 40,
        1120, 790, owner, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (element_table_window == nullptr)
    {
        MessageBoxW(owner, L"Не удалось открыть таблицу элементов.",
            L"Таблица элементов", MB_OK | MB_ICONERROR);
        return;
    }
    ShowWindow(element_table_window, SW_SHOW);
    UpdateWindow(element_table_window);
}

void show_chart_window(HWND owner)
{
    if (chart_window != nullptr)
    {
        ShowWindow(chart_window, SW_SHOW);
        SetForegroundWindow(chart_window);
        return;
    }

    static bool class_registered = false;
    if (!class_registered)
    {
        WNDCLASSEXW window_class{};
        window_class.cbSize = sizeof(window_class);
        window_class.lpfnWndProc = chart_window_procedure;
        window_class.hInstance = GetModuleHandleW(nullptr);
        window_class.hCursor =
            LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        window_class.hbrBackground = nullptr;
        window_class.lpszClassName = chart_window_class_name;
        if (RegisterClassExW(&window_class) == 0 &&
            GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        {
            MessageBoxW(owner, L"Не удалось зарегистрировать окно графиков.",
                L"Графики", MB_OK | MB_ICONERROR);
            return;
        }
        class_registered = true;
    }

    if (!chart_selection_initialized)
    {
        capture_chart_particle_selection();
    }

    if (chart_samples.size() != chart_sample_capacity)
    {
        chart_samples.resize(chart_sample_capacity);
        chart_sample_count = 0;
        chart_next_sample = 0;
        chart_last_recorded_step = 0;
    }
    chart_recording = true;
    RECT owner_rect{};
    GetWindowRect(owner, &owner_rect);
    chart_window = CreateWindowExW(0, chart_window_class_name,
        localized_text(L"Bonderium — графики симуляции",
            L"Bonderium — Simulation Charts"),
        WS_OVERLAPPEDWINDOW,
        owner_rect.left + 80, owner_rect.top + 60, 1000, 650,
        owner, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (chart_window == nullptr)
    {
        chart_recording = false;
        MessageBoxW(owner, L"Не удалось создать окно графиков.",
            L"Графики", MB_OK | MB_ICONERROR);
        return;
    }
    ShowWindow(chart_window, SW_SHOW);
    UpdateWindow(chart_window);
}

void toggle_selected_particles_fixed(HWND window)
{
    const std::vector<std::size_t> selection = current_selection();
    if (selection.empty())
    {
        MessageBoxW(window, L"Сначала выберите одну или несколько молекул.",
            L"Заморозка молекул", MB_OK | MB_ICONINFORMATION);
        return;
    }
    bool should_freeze = false;
    for (const std::size_t index : selection)
    {
        if (index < simulation_engine.particles().size() &&
            !simulation_engine.particles()[index].fixed)
        {
            should_freeze = true;
            break;
        }
    }
    for (const std::size_t index : selection)
    {
        if (!simulation_engine.set_particle_fixed(index, should_freeze))
        {
            MessageBoxW(window, L"Не удалось изменить состояние молекулы.",
                L"Ошибка симуляции", MB_OK | MB_ICONERROR);
            return;
        }
    }
    invalidate_simulation_ui(window, true);
}

void select_or_toggle_particle(HWND window, std::uint64_t molecule_id)
{
    if (molecule_id == 0)
    {
        selected_molecule_id = 0;
        selected_particles.clear();
        invalidate_simulation_ui(window, false);
        return;
    }
    const std::size_t index = static_cast<std::size_t>(molecule_id - 1);
    selected_molecule_id = molecule_id;
    if (molecular_tool == MolecularTool::multi_select)
    {
        const auto selected = std::find(
            selected_particles.begin(), selected_particles.end(), index);
        if (selected == selected_particles.end())
        {
            selected_particles.push_back(index);
        }
        else
        {
            selected_particles.erase(selected);
            selected_molecule_id = selected_particles.empty()
                ? 0 : static_cast<std::uint64_t>(selected_particles.back() + 1);
        }
    }
    else
    {
        selected_particles.clear();
    }
    invalidate_simulation_ui(window, false);
}

bool parse_input_number(const wchar_t* text, double& value)
{
    wchar_t* end = nullptr;
    value = std::wcstod(text, &end);
    return end != text && *end == L'\0' && std::isfinite(value);
}

constexpr int calculator_formula_id = 2101;
constexpr int calculator_expression_id = 2102;
constexpr int calculator_parameter_id = 2110;
constexpr int calculator_run_id = 2120;
constexpr int calculator_insert_result_id = 2121;
constexpr int calculator_open_note_id = 2122;
constexpr int calculator_save_note_id = 2123;
constexpr int calculator_result_id = 2124;
constexpr int calculator_history_id = 2125;
constexpr int calculator_notes_id = 2126;
constexpr int calculator_note_path_id = 2127;
constexpr std::size_t calculator_maximum_note_bytes = 4 * 1024 * 1024;
WNDPROC calculator_edit_original_procedure = nullptr;
HBRUSH calculator_control_background = nullptr;

std::wstring control_text(HWND control)
{
    const int length = GetWindowTextLengthW(control);
    if (length <= 0)
    {
        return {};
    }
    std::wstring text(static_cast<std::size_t>(length) + 1, L'\0');
    const int copied = GetWindowTextW(
        control, text.data(), static_cast<int>(text.size()));
    text.resize(static_cast<std::size_t>((std::max)(copied, 0)));
    return text;
}

bool narrow_ascii_expression(const std::wstring& wide, std::string& expression)
{
    expression.clear();
    expression.reserve(wide.size());
    for (const wchar_t character : wide)
    {
        if (character < 0x20 || character > 0x7e)
        {
            return false;
        }
        expression.push_back(static_cast<char>(character));
    }
    return true;
}

bool parse_calculator_value(const wchar_t* text, double& value)
{
    if (parse_input_number(text, value))
    {
        return true;
    }
    std::string expression;
    std::string error;
    return narrow_ascii_expression(text, expression) &&
        physics_calculator::evaluate(expression, value, error);
}

void set_calculator_title()
{
    if (calculator_window == nullptr)
    {
        return;
    }
    SetWindowTextW(calculator_window,
        calculator_note_dirty
            ? localized_text(L"Bonderium — калькулятор и блокнот *",
                L"Bonderium — Calculator and Notebook *")
            : localized_text(L"Bonderium — калькулятор и блокнот",
                L"Bonderium — Calculator and Notebook"));
}

void set_calculator_mode(int mode, bool reset_values = true)
{
    static const wchar_t* labels[6][3]{
        {L"", L"", L""},
        {localized_text(L"Масса m (кг)", L"Mass m (kg)"),
            localized_text(L"Скорость v (м/с)", L"Velocity v (m/s)"),
            L""},
        {localized_text(L"Масса m (кг)", L"Mass m (kg)"),
            localized_text(L"Скорость v (м/с)", L"Velocity v (m/s)"),
            L""},
        {localized_text(L"Сила F (Н)", L"Force F (N)"),
            localized_text(L"Масса m (кг)", L"Mass m (kg)"), L""},
        {localized_text(L"Заряд q₁ (Кл)", L"Charge q₁ (C)"),
            localized_text(L"Заряд q₂ (Кл)", L"Charge q₂ (C)"),
            localized_text(L"Расстояние r (м)", L"Distance r (m)")},
        {localized_text(L"Количество вещества n (моль)",
                L"Amount of substance n (mol)"),
            localized_text(L"Температура T (К)", L"Temperature T (K)"),
            localized_text(L"Объём V (м³)", L"Volume V (m³)")}};
    static const wchar_t* defaults[6][3]{
        {L"", L"", L""},
        {L"1", L"1", L""},
        {L"1", L"1", L""},
        {L"1", L"1", L""},
        {L"1e-6", L"1e-6", L"1"},
        {L"1", L"273.15", L"1"}};
    const bool expression_mode = mode == 0 || mode >= 7;
    const bool physical_formula = mode >= 1 && mode <= 6;
    int parameter_count = 0;
    if (physical_formula)
    {
        parameter_count = mode >= 4 ? 3 : 2;
    }
    else if (mode == 7)
    {
        parameter_count = 2;
    }
    else if (mode == 8)
    {
        parameter_count = 2;
    }
    ShowWindow(calculator_expression_edit,
        expression_mode ? SW_SHOW : SW_HIDE);
    for (int index = 0; index < 3; ++index)
    {
        const bool visible = index < parameter_count;
        ShowWindow(calculator_parameter_labels[index],
            visible ? SW_SHOW : SW_HIDE);
        ShowWindow(calculator_parameter_edits[index],
            visible ? SW_SHOW : SW_HIDE);
        if (visible)
        {
            const wchar_t* label = L"";
            const wchar_t* value = L"";
            if (physical_formula)
            {
                const int formula_index = mode;
                label = labels[formula_index - 1][index];
                value = defaults[formula_index - 1][index];
            }
            else if (mode == 7)
            {
                label = index == 0
                    ? localized_text(L"Точка x", L"Point x")
                    : localized_text(L"Шаг h > 0", L"Step h > 0");
                value = index == 0 ? L"1" : L"0.001";
            }
            else
            {
                label = index == 0
                    ? localized_text(L"Нижний предел a", L"Lower bound a")
                    : localized_text(L"Верхний предел b", L"Upper bound b");
                value = index == 0 ? L"0" : L"pi";
            }
            SetWindowTextW(calculator_parameter_labels[index], label);
            if (reset_values)
            {
                SetWindowTextW(calculator_parameter_edits[index], value);
            }
        }
    }
    if (reset_values && mode == 0)
    {
        SetWindowTextW(calculator_expression_edit,
            L"sin(pi/4) + sqrt(2)");
    }
    else if (reset_values && (mode == 7 || mode == 8))
    {
        SetWindowTextW(calculator_expression_edit, L"sin(x)");
    }
    else if (reset_values)
    {
        SetWindowTextW(calculator_expression_edit, L"");
    }
    if (reset_values && calculator_window != nullptr)
    {
        SetFocus(expression_mode
            ? calculator_expression_edit
            : calculator_parameter_edits[0]);
    }
}

void refresh_calculator_language()
{
    if (calculator_window == nullptr)
    {
        return;
    }
    const int selected_mode = static_cast<int>(SendMessageW(
        calculator_formula_combo, CB_GETCURSEL, 0, 0));
    const wchar_t* modes[]{
        localized_text(L"Научный калькулятор", L"Scientific calculator"),
        localized_text(L"Кинетическая энергия  E = mv²/2",
            L"Kinetic energy  E = mv²/2"),
        localized_text(L"Импульс  p = mv", L"Momentum  p = mv"),
        localized_text(L"Второй закон Ньютона  a = F/m",
            L"Newton's second law  a = F/m"),
        localized_text(L"Потенциальная энергия Кулона",
            L"Coulomb potential energy"),
        localized_text(L"Сила Кулона", L"Coulomb force"),
        localized_text(L"Идеальный газ  p = nRT/V",
            L"Ideal gas  p = nRT/V"),
        localized_text(L"Численная производная f'(x)",
            L"Numerical derivative f'(x)"),
        localized_text(L"Определённый интеграл Симпсона",
            L"Simpson's definite integral")};
    SendMessageW(calculator_formula_combo, CB_RESETCONTENT, 0, 0);
    for (const wchar_t* mode : modes)
    {
        SendMessageW(calculator_formula_combo, CB_ADDSTRING,
            0, reinterpret_cast<LPARAM>(mode));
    }
    SendMessageW(calculator_formula_combo, CB_SETCURSEL,
        static_cast<WPARAM>(selected_mode), 0);
    set_calculator_mode(selected_mode, false);
    SetWindowTextW(GetDlgItem(calculator_window, calculator_run_id),
        localized_text(L"Вычислить", L"Calculate"));
    SetWindowTextW(GetDlgItem(calculator_window, calculator_insert_result_id),
        localized_text(L"Вставить результат в заметку",
            L"Insert result into notes"));
    SetWindowTextW(calculator_open_note_button,
        localized_text(L"Открыть", L"Open"));
    SetWindowTextW(calculator_save_note_button,
        localized_text(L"Сохранить", L"Save"));
    if (calculator_note_path.empty())
    {
        SetWindowTextW(calculator_note_path_control,
            localized_text(L"Новая заметка", L"New note"));
    }
    if (calculator_result_control != nullptr)
    {
        wchar_t result[256]{};
        GetWindowTextW(calculator_result_control, result,
            static_cast<int>(std::size(result)));
        if (std::wstring_view(result) ==
            L"Введите выражение или выберите формулу.")
        {
            SetWindowTextW(calculator_result_control,
                localized_text(L"Введите выражение или выберите формулу.",
                    L"Enter an expression or select a formula."));
        }
    }
    set_calculator_title();
    InvalidateRect(calculator_window, nullptr, TRUE);
}

void show_calculator_result(const std::wstring& message)
{
    SetWindowTextW(calculator_result_control, message.c_str());
}

void run_calculator(HWND window)
{
    const int mode = static_cast<int>(SendMessageW(
        calculator_formula_combo, CB_GETCURSEL, 0, 0));
    double result = 0.0;
    std::string error;
    bool succeeded = false;
    std::wstring expression_text;
    std::wstring result_label = L"Результат";
    const wchar_t* unit = L"";
    const std::wstring input_text = control_text(calculator_expression_edit);

    if (mode == 0 || mode == 7 || mode == 8)
    {
        std::string expression;
        if (!narrow_ascii_expression(input_text, expression))
        {
            show_calculator_result(
                L"Ошибка: используйте ASCII-имена функций и десятичную точку.");
            return;
        }
        if (mode == 0)
        {
            succeeded = physics_calculator::evaluate(
                expression, result, error);
        }
        else if (mode == 7)
        {
            double x = 0.0;
            double step = 0.0;
            const std::wstring x_text =
                control_text(calculator_parameter_edits[0]);
            const std::wstring step_text =
                control_text(calculator_parameter_edits[1]);
            succeeded = parse_input_number(x_text.c_str(), x) &&
                parse_input_number(step_text.c_str(), step) &&
                physics_calculator::differentiate(
                    expression, x, step, result, error);
            result_label = L"Производная";
        }
        else
        {
            double start = 0.0;
            double end = 0.0;
            const std::wstring start_text =
                control_text(calculator_parameter_edits[0]);
            const std::wstring end_text =
                control_text(calculator_parameter_edits[1]);
            succeeded = parse_calculator_value(start_text.c_str(), start) &&
                parse_calculator_value(end_text.c_str(), end) &&
                physics_calculator::integrate(
                    expression, start, end, 1000, result, error);
            result_label = L"Интеграл (1000 интервалов Симпсона)";
        }
        expression_text = input_text;
    }
    else
    {
        std::array<double, 3> values{};
        const std::size_t count = mode >= 4 ? 3 : 2;
        for (std::size_t index = 0; index < count; ++index)
        {
            const std::wstring value =
                control_text(calculator_parameter_edits[index]);
            if (!parse_input_number(value.c_str(), values[index]))
            {
                show_calculator_result(
                    L"Ошибка: введите конечное число в каждое поле (точка для дроби).");
                return;
            }
        }
        physics_calculator::Formula formula{};
        switch (mode)
        {
        case 1:
            formula = physics_calculator::Formula::kinetic_energy;
            result_label = L"Кинетическая энергия";
            unit = L"Дж";
            break;
        case 2:
            formula = physics_calculator::Formula::momentum;
            result_label = L"Импульс";
            unit = L"кг·м/с";
            break;
        case 3:
            formula = physics_calculator::Formula::acceleration;
            result_label = L"Ускорение";
            unit = L"м/с²";
            break;
        case 4:
            formula = physics_calculator::Formula::coulomb_potential;
            result_label = L"Электростатическая потенциальная энергия";
            unit = L"Дж";
            break;
        case 5:
            formula = physics_calculator::Formula::coulomb_force;
            result_label = L"Сила Кулона";
            unit = L"Н";
            break;
        case 6:
            formula = physics_calculator::Formula::ideal_gas_pressure;
            result_label = L"Давление идеального газа";
            unit = L"Па";
            break;
        default:
            return;
        }
        succeeded = physics_calculator::calculate(
            formula, values, result, error);
    }

    if (!succeeded)
    {
        std::wstring message = L"Ошибка: ";
        if (error.empty())
        {
            message += L"проверьте значения и границы интегрирования.";
        }
        else
        {
            message.append(error.begin(), error.end());
        }
        show_calculator_result(message);
        return;
    }

    wchar_t formatted[192]{};
    std::swprintf(formatted, std::size(formatted), L"%s = %.12g %s",
        result_label.c_str(), result, unit);
    show_calculator_result(formatted);
    std::wstring history = formatted;
    if (!expression_text.empty())
    {
        history += L"  [";
        history += expression_text;
        history += L"]";
    }
    SendMessageW(calculator_history_list, LB_ADDSTRING, 0,
        reinterpret_cast<LPARAM>(history.c_str()));
    const LRESULT item_count =
        SendMessageW(calculator_history_list, LB_GETCOUNT, 0, 0);
    if (item_count > 100)
    {
        SendMessageW(calculator_history_list, LB_DELETESTRING, 0, 0);
    }
    const LRESULT current_count =
        SendMessageW(calculator_history_list, LB_GETCOUNT, 0, 0);
    SendMessageW(calculator_history_list, LB_SETTOPINDEX,
        (std::max)(static_cast<LRESULT>(0), current_count - 1), 0);
    SetFocus(window);
}

bool read_calculator_note(const std::wstring& path, std::wstring& text)
{
    const DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES)
    {
        return false;
    }
    if ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
    {
        SetLastError(ERROR_ACCESS_DENIED);
        return false;
    }
    std::ifstream input(std::filesystem::path(path), std::ios::binary);
    if (!input)
    {
        SetLastError(ERROR_ACCESS_DENIED);
        return false;
    }
    input.seekg(0, std::ios::end);
    const std::streamoff size = input.tellg();
    if (size < 0 ||
        static_cast<std::uint64_t>(size) > calculator_maximum_note_bytes)
    {
        SetLastError(ERROR_FILE_TOO_LARGE);
        return false;
    }
    input.seekg(0, std::ios::beg);
    std::vector<char> bytes(static_cast<std::size_t>(size));
    if (!bytes.empty())
    {
        input.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        if (!input)
        {
            SetLastError(ERROR_READ_FAULT);
            return false;
        }
    }
    if (bytes.size() >= 2 &&
        static_cast<unsigned char>(bytes[0]) == 0xff &&
        static_cast<unsigned char>(bytes[1]) == 0xfe)
    {
        if ((bytes.size() - 2) % 2 != 0)
        {
            SetLastError(ERROR_NO_UNICODE_TRANSLATION);
            return false;
        }
        text.resize((bytes.size() - 2) / 2);
        for (std::size_t index = 0; index < text.size(); ++index)
        {
            text[index] = static_cast<wchar_t>(
                static_cast<unsigned char>(bytes[2 + index * 2]) |
                (static_cast<unsigned char>(bytes[3 + index * 2]) << 8));
        }
    }
    else
    {
        std::size_t offset =
            bytes.size() >= 3 &&
            static_cast<unsigned char>(bytes[0]) == 0xef &&
            static_cast<unsigned char>(bytes[1]) == 0xbb &&
            static_cast<unsigned char>(bytes[2]) == 0xbf
                ? 3 : 0;
        if (std::find(bytes.begin() + static_cast<std::ptrdiff_t>(offset),
                bytes.end(), '\0') != bytes.end())
        {
            SetLastError(ERROR_NO_UNICODE_TRANSLATION);
            return false;
        }
        const char* data = bytes.empty() ? "" : bytes.data() + offset;
        const int length = static_cast<int>(bytes.size() - offset);
        int wide_length = length == 0 ? 0
            : MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                data, length, nullptr, 0);
        UINT code_page = CP_UTF8;
        DWORD flags = MB_ERR_INVALID_CHARS;
        if (wide_length == 0 && length != 0 && offset == 0)
        {
            code_page = CP_ACP;
            flags = 0;
            wide_length = MultiByteToWideChar(
                code_page, flags, data, length, nullptr, 0);
        }
        if (wide_length == 0 && length != 0)
        {
            SetLastError(ERROR_NO_UNICODE_TRANSLATION);
            return false;
        }
        text.resize(static_cast<std::size_t>(wide_length));
        if (wide_length != 0 &&
            MultiByteToWideChar(code_page, flags, data, length,
                text.data(), wide_length) != wide_length)
        {
            return false;
        }
    }
    if (text.find(L'\0') != std::wstring::npos)
    {
        SetLastError(ERROR_NO_UNICODE_TRANSLATION);
        return false;
    }
    return true;
}

bool save_calculator_note(HWND window)
{
    std::wstring path = calculator_note_path;
    if (path.empty())
    {
        wchar_t filename[32768]{};
        OPENFILENAMEW dialog{};
        dialog.lStructSize = sizeof(dialog);
        dialog.hwndOwner = window;
        dialog.lpstrFilter =
            L"Текстовые файлы (*.txt)\0*.txt\0Все файлы (*.*)\0*.*\0\0";
        dialog.lpstrFile = filename;
        dialog.nMaxFile = static_cast<DWORD>(std::size(filename));
        dialog.lpstrDefExt = L"txt";
        dialog.Flags = OFN_EXPLORER | OFN_PATHMUSTEXIST |
            OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;
        if (!GetSaveFileNameW(&dialog))
        {
            if (CommDlgExtendedError() != 0)
            {
                MessageBoxW(window, L"Не удалось открыть диалог сохранения.",
                    L"Блокнот", MB_OK | MB_ICONERROR);
            }
            return false;
        }
        path = filename;
    }

    const std::wstring text = control_text(calculator_notes_edit);
    const int byte_count = text.empty() ? 0 : WideCharToMultiByte(
        CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
        static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    if (byte_count == 0 && !text.empty())
    {
        MessageBoxW(window, L"Не удалось преобразовать заметку в UTF-8.",
            L"Блокнот", MB_OK | MB_ICONERROR);
        return false;
    }
    if (static_cast<std::size_t>(byte_count) > calculator_maximum_note_bytes)
    {
        MessageBoxW(window, L"Заметка превышает ограничение в 4 МиБ.",
            L"Блокнот", MB_OK | MB_ICONERROR);
        return false;
    }
    std::vector<char> bytes(static_cast<std::size_t>(byte_count));
    if (byte_count != 0 &&
        WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
            static_cast<int>(text.size()), bytes.data(), byte_count,
            nullptr, nullptr) != byte_count)
    {
        MessageBoxW(window, L"Не удалось преобразовать заметку в UTF-8.",
            L"Блокнот", MB_OK | MB_ICONERROR);
        return false;
    }
    std::filesystem::path target(path);
    std::filesystem::path temporary = target;
    temporary += L".tmp-" + std::to_wstring(GetTickCount64());
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        const char bom[]{static_cast<char>(0xef),
            static_cast<char>(0xbb), static_cast<char>(0xbf)};
        if (output)
        {
            output.write(bom, sizeof(bom));
            if (!bytes.empty())
            {
                output.write(bytes.data(),
                    static_cast<std::streamsize>(bytes.size()));
            }
            output.flush();
        }
        if (!output)
        {
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            MessageBoxW(window, L"Не удалось записать файл заметок.",
                L"Блокнот", MB_OK | MB_ICONERROR);
            return false;
        }
    }
    if (!MoveFileExW(temporary.c_str(), target.c_str(),
            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
    {
        const DWORD error = GetLastError();
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        wchar_t message[160]{};
        std::swprintf(message, std::size(message),
            L"Не удалось сохранить заметку (ошибка Windows %lu).",
            error);
        MessageBoxW(window, message, L"Блокнот", MB_OK | MB_ICONERROR);
        return false;
    }
    calculator_note_path = path;
    calculator_note_dirty = false;
    SetWindowTextW(calculator_note_path_control, path.c_str());
    set_calculator_title();
    return true;
}

bool confirm_calculator_note_discard(HWND window)
{
    if (!calculator_note_dirty)
    {
        return true;
    }
    const int answer = MessageBoxW(window,
        L"Заметка изменена. Сохранить изменения перед продолжением?",
        L"Несохранённая заметка", MB_YESNOCANCEL | MB_ICONWARNING);
    if (answer == IDCANCEL)
    {
        return false;
    }
    return answer != IDYES || save_calculator_note(window);
}

void open_calculator_note(HWND window)
{
    wchar_t filename[32768]{};
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = window;
    dialog.lpstrFilter =
        L"Текстовые файлы (*.txt)\0*.txt\0Все файлы (*.*)\0*.*\0\0";
    dialog.lpstrFile = filename;
    dialog.nMaxFile = static_cast<DWORD>(std::size(filename));
    dialog.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST |
        OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&dialog))
    {
        if (CommDlgExtendedError() != 0)
        {
            MessageBoxW(window, L"Не удалось открыть диалог выбора файла.",
                L"Блокнот", MB_OK | MB_ICONERROR);
        }
        return;
    }
    if (!confirm_calculator_note_discard(window))
    {
        return;
    }
    std::wstring text;
    if (!read_calculator_note(filename, text))
    {
        const DWORD error = GetLastError();
        wchar_t message[192]{};
        std::swprintf(message, std::size(message),
            L"Не удалось прочитать файл заметок (ошибка Windows %lu).",
            error);
        MessageBoxW(window, message, L"Блокнот", MB_OK | MB_ICONERROR);
        return;
    }
    SetWindowTextW(calculator_notes_edit, text.c_str());
    calculator_note_path = filename;
    calculator_note_dirty = false;
    SetWindowTextW(calculator_note_path_control, filename);
    set_calculator_title();
}

LRESULT CALLBACK calculator_edit_procedure(
    HWND control, UINT message, WPARAM w_param, LPARAM l_param)
{
    if (message == WM_KEYDOWN && w_param == VK_RETURN)
    {
        HWND parent = GetParent(control);
        SendMessageW(parent, WM_COMMAND,
            MAKEWPARAM(calculator_run_id, BN_CLICKED),
            reinterpret_cast<LPARAM>(GetDlgItem(parent, calculator_run_id)));
        return 0;
    }
    return CallWindowProcW(calculator_edit_original_procedure,
        control, message, w_param, l_param);
}

LRESULT CALLBACK calculator_window_procedure(
    HWND window, UINT message, WPARAM w_param, LPARAM l_param)
{
    if (message == WM_ERASEBKGND)
    {
        return 1;
    }
    if (message == WM_CREATE)
    {
        calculator_control_background = CreateSolidBrush(surface_color);
        calculator_formula_combo = CreateWindowExW(WS_EX_CLIENTEDGE,
            L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL |
                CBS_DROPDOWNLIST,
            0, 0, 0, 240, window,
            reinterpret_cast<HMENU>(calculator_formula_id),
            GetModuleHandleW(nullptr), nullptr);
        calculator_expression_edit = CreateWindowExW(WS_EX_CLIENTEDGE,
            L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
            0, 0, 0, 28, window,
            reinterpret_cast<HMENU>(calculator_expression_id),
            GetModuleHandleW(nullptr), nullptr);
        for (int index = 0; index < 3; ++index)
        {
            calculator_parameter_labels[index] = CreateWindowExW(0,
                L"STATIC", L"", WS_CHILD | SS_LEFT,
                0, 0, 0, 24, window, nullptr,
                GetModuleHandleW(nullptr), nullptr);
            calculator_parameter_edits[index] = CreateWindowExW(
                WS_EX_CLIENTEDGE, L"EDIT", L"",
                WS_CHILD | ES_AUTOHSCROLL, 0, 0, 0, 28, window,
                reinterpret_cast<HMENU>(
                    calculator_parameter_id + index),
                GetModuleHandleW(nullptr), nullptr);
        }
        const auto create_button = [window](const wchar_t* title, int id)
        {
            return CreateWindowExW(0, L"BUTTON", title,
                WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                0, 0, 0, 32, window, reinterpret_cast<HMENU>(id),
                GetModuleHandleW(nullptr), nullptr);
        };
        HWND run_button = create_button(
            localized_text(L"Вычислить", L"Calculate"), calculator_run_id);
        HWND insert_button = create_button(
            localized_text(L"Вставить результат в заметку",
                L"Insert result into notes"),
            calculator_insert_result_id);
        calculator_open_note_button =
            create_button(localized_text(L"Открыть", L"Open"),
                calculator_open_note_id);
        calculator_save_note_button =
            create_button(localized_text(L"Сохранить", L"Save"),
                calculator_save_note_id);
        calculator_result_control = CreateWindowExW(WS_EX_CLIENTEDGE,
            L"STATIC", localized_text(
                L"Введите выражение или выберите формулу.",
                L"Enter an expression or select a formula."),
            WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
            0, 0, 0, 54, window,
            reinterpret_cast<HMENU>(calculator_result_id),
            GetModuleHandleW(nullptr), nullptr);
        calculator_history_list = CreateWindowExW(WS_EX_CLIENTEDGE,
            L"LISTBOX", L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL |
                LBS_NOINTEGRALHEIGHT | LBS_NOTIFY,
            0, 0, 0, 100, window,
            reinterpret_cast<HMENU>(calculator_history_id),
            GetModuleHandleW(nullptr), nullptr);
        calculator_notes_edit = CreateWindowExW(WS_EX_CLIENTEDGE,
            L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_MULTILINE |
                ES_AUTOVSCROLL | ES_WANTRETURN | WS_VSCROLL,
            0, 0, 0, 100, window,
            reinterpret_cast<HMENU>(calculator_notes_id),
            GetModuleHandleW(nullptr), nullptr);
        calculator_note_path_control = CreateWindowExW(0, L"STATIC",
            localized_text(L"Новая заметка", L"New note"),
            WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
            0, 0, 0, 22, window,
            reinterpret_cast<HMENU>(calculator_note_path_id),
            GetModuleHandleW(nullptr), nullptr);
        HWND controls[]{
            calculator_formula_combo, calculator_expression_edit,
            calculator_parameter_labels[0], calculator_parameter_labels[1],
            calculator_parameter_labels[2], calculator_parameter_edits[0],
            calculator_parameter_edits[1], calculator_parameter_edits[2],
            run_button, insert_button, calculator_open_note_button,
            calculator_save_note_button, calculator_result_control,
            calculator_history_list, calculator_notes_edit,
            calculator_note_path_control};
        if (calculator_control_background == nullptr ||
            std::find(std::begin(controls), std::end(controls), nullptr) !=
                std::end(controls))
        {
            MessageBoxW(window, L"Не удалось создать элементы калькулятора.",
                L"Калькулятор", MB_OK | MB_ICONERROR);
            return -1;
        }
        SendMessageW(calculator_formula_combo, WM_SETFONT,
            reinterpret_cast<WPARAM>(small_font), TRUE);
        SendMessageW(calculator_notes_edit, EM_SETLIMITTEXT,
            static_cast<WPARAM>(calculator_maximum_note_bytes), 0);
        for (HWND control : controls)
        {
            SendMessageW(control, WM_SETFONT,
                reinterpret_cast<WPARAM>(small_font), TRUE);
        }
        const wchar_t* modes[]{
            localized_text(L"Научный калькулятор",
                L"Scientific calculator"),
            localized_text(L"Кинетическая энергия  E = mv²/2",
                L"Kinetic energy  E = mv²/2"),
            localized_text(L"Импульс  p = mv", L"Momentum  p = mv"),
            localized_text(L"Второй закон Ньютона  a = F/m",
                L"Newton's second law  a = F/m"),
            localized_text(L"Потенциальная энергия Кулона",
                L"Coulomb potential energy"),
            localized_text(L"Сила Кулона", L"Coulomb force"),
            localized_text(L"Идеальный газ  p = nRT/V",
                L"Ideal gas  p = nRT/V"),
            localized_text(L"Численная производная f'(x)",
                L"Numerical derivative f'(x)"),
            localized_text(L"Определённый интеграл Симпсона",
                L"Simpson's definite integral")};
        for (const wchar_t* mode : modes)
        {
            SendMessageW(calculator_formula_combo, CB_ADDSTRING,
                0, reinterpret_cast<LPARAM>(mode));
        }
        SendMessageW(calculator_formula_combo, CB_SETCURSEL, 0, 0);
        calculator_edit_original_procedure =
            reinterpret_cast<WNDPROC>(SetWindowLongPtrW(
                calculator_expression_edit, GWLP_WNDPROC,
                reinterpret_cast<LONG_PTR>(calculator_edit_procedure)));
        for (HWND edit : calculator_parameter_edits)
        {
            SetWindowLongPtrW(edit, GWLP_WNDPROC,
                reinterpret_cast<LONG_PTR>(calculator_edit_procedure));
        }
        SetWindowTextW(calculator_expression_edit,
            L"sin(pi/4) + sqrt(2)");
        set_calculator_mode(0);
        return 0;
    }
    if (message == WM_CTLCOLORSTATIC || message == WM_CTLCOLOREDIT ||
        message == WM_CTLCOLORLISTBOX)
    {
        HDC context = reinterpret_cast<HDC>(w_param);
        SetTextColor(context, primary_text_color);
        SetBkColor(context, surface_color);
        return reinterpret_cast<LRESULT>(calculator_control_background);
    }
    if (message == WM_SIZE)
    {
        const int width = LOWORD(l_param);
        const int height = HIWORD(l_param);
        const int split = (std::max)(470, (width - 72) / 2);
        const int right_left = split + 36;
        const int right_width = (std::max)(320, width - right_left - 28);
        MoveWindow(calculator_formula_combo, 28, 72, split - 28, 260, TRUE);
        MoveWindow(calculator_expression_edit, 28, 132, split - 28, 32, TRUE);
        for (int index = 0; index < 3; ++index)
        {
            const int top = 184 + index * 52;
            MoveWindow(calculator_parameter_labels[index],
                28, top, split - 230, 28, TRUE);
            MoveWindow(calculator_parameter_edits[index],
                split - 190, top - 4, 162, 30, TRUE);
        }
        MoveWindow(GetDlgItem(window, calculator_run_id),
            28, 350, 142, 36, TRUE);
        MoveWindow(GetDlgItem(window, calculator_insert_result_id),
            180, 350, split - 208, 36, TRUE);
        MoveWindow(calculator_result_control,
            28, 402, split - 28, 56, TRUE);
        MoveWindow(calculator_history_list, 28, 470,
            split - 28, (std::max)(80, height - 494), TRUE);
        MoveWindow(calculator_open_note_button,
            right_left, 72, 108, 34, TRUE);
        MoveWindow(calculator_save_note_button,
            right_left + 118, 72, 108, 34, TRUE);
        MoveWindow(calculator_note_path_control,
            right_left, 111, right_width, 24, TRUE);
        MoveWindow(calculator_notes_edit,
            right_left, 142, right_width, (std::max)(120, height - 166), TRUE);
        InvalidateRect(window, nullptr, FALSE);
        return 0;
    }
    if (message == WM_GETMINMAXINFO)
    {
        auto* limits = reinterpret_cast<MINMAXINFO*>(l_param);
        limits->ptMinTrackSize.x = 1050;
        limits->ptMinTrackSize.y = 680;
        return 0;
    }
    if (message == WM_COMMAND)
    {
        const int control_id = LOWORD(w_param);
        if (control_id == calculator_formula_id &&
            HIWORD(w_param) == CBN_SELCHANGE)
        {
            set_calculator_mode(static_cast<int>(SendMessageW(
                calculator_formula_combo, CB_GETCURSEL, 0, 0)));
            return 0;
        }
        if (control_id == calculator_notes_id &&
            HIWORD(w_param) == EN_CHANGE)
        {
            calculator_note_dirty = true;
            set_calculator_title();
            return 0;
        }
        if (control_id == calculator_run_id)
        {
            run_calculator(window);
            return 0;
        }
        if (control_id == calculator_insert_result_id)
        {
            const std::wstring result = control_text(calculator_result_control);
            if (!result.empty())
            {
                SendMessageW(calculator_notes_edit, EM_SETSEL,
                    static_cast<WPARAM>(-1), static_cast<LPARAM>(-1));
                const std::wstring addition =
                    (control_text(calculator_notes_edit).empty()
                        ? L"" : L"\r\n") + result + L"\r\n";
                SendMessageW(calculator_notes_edit, EM_REPLACESEL, TRUE,
                    reinterpret_cast<LPARAM>(addition.c_str()));
                SetFocus(calculator_notes_edit);
            }
            return 0;
        }
        if (control_id == calculator_open_note_id)
        {
            open_calculator_note(window);
            return 0;
        }
        if (control_id == calculator_save_note_id)
        {
            save_calculator_note(window);
            return 0;
        }
        if (control_id == calculator_history_id &&
            HIWORD(w_param) == LBN_DBLCLK)
        {
            const LRESULT selection = SendMessageW(
                calculator_history_list, LB_GETCURSEL, 0, 0);
            if (selection != LB_ERR)
            {
                const LRESULT length = SendMessageW(
                    calculator_history_list, LB_GETTEXTLEN, selection, 0);
                std::wstring text(static_cast<std::size_t>(length) + 1, L'\0');
                SendMessageW(calculator_history_list, LB_GETTEXT,
                    selection, reinterpret_cast<LPARAM>(text.data()));
                text.resize(static_cast<std::size_t>(length));
                SendMessageW(calculator_notes_edit, EM_SETSEL,
                    static_cast<WPARAM>(-1), static_cast<LPARAM>(-1));
                SendMessageW(calculator_notes_edit, EM_REPLACESEL, TRUE,
                    reinterpret_cast<LPARAM>(text.c_str()));
            }
            return 0;
        }
    }
    if (message == WM_CLOSE)
    {
        if (confirm_calculator_note_discard(window))
        {
            DestroyWindow(window);
        }
        return 0;
    }
    if (message == WM_DESTROY)
    {
        if (calculator_window == window)
        {
            calculator_window = nullptr;
            calculator_formula_combo = nullptr;
            calculator_expression_edit = nullptr;
            std::fill(std::begin(calculator_parameter_labels),
                std::end(calculator_parameter_labels), nullptr);
            std::fill(std::begin(calculator_parameter_edits),
                std::end(calculator_parameter_edits), nullptr);
            calculator_result_control = nullptr;
            calculator_history_list = nullptr;
            calculator_notes_edit = nullptr;
            calculator_save_note_button = nullptr;
            calculator_open_note_button = nullptr;
            calculator_note_path_control = nullptr;
            calculator_note_path.clear();
            calculator_note_dirty = false;
            calculator_edit_original_procedure = nullptr;
        }
        if (calculator_control_background != nullptr)
        {
            DeleteObject(calculator_control_background);
            calculator_control_background = nullptr;
        }
        return 0;
    }
    if (message == WM_PAINT)
    {
        PAINTSTRUCT paint{};
        HDC context = BeginPaint(window, &paint);
        RECT client{};
        GetClientRect(window, &client);
        fill_rectangle(context, client, canvas_color);
        const int split = (std::max)(
            470, (static_cast<int>(client.right) - 72) / 2);
        draw_text(context, L"ФИЗИКА И ВЫСШАЯ МАТЕМАТИКА",
            RECT{28, 24, split, 56}, primary_text_color, button_font);
        draw_text(context, L"БЛОКНОТ",
            RECT{split + 36, 24, client.right - 28, 56},
            primary_text_color, button_font);
        draw_text(context, localized_text(
                L"Формула или операция", L"Formula or operation"),
            RECT{28, 52, split, 70}, muted_text_color, small_font);
        draw_text(context, localized_text(
                L"Выражение или функция f(x)", L"Expression or function f(x)"),
            RECT{28, 108, split, 128}, muted_text_color, small_font);
        draw_text(context, localized_text(L"Параметры", L"Parameters"),
            RECT{28, 162, split, 182}, muted_text_color, small_font);
        draw_text(context, localized_text(
                L"История вычислений · двойной щелчок вставляет строку в заметку",
                L"Calculation history · double-click inserts a line into notes"),
            RECT{28, 462, split, 484}, muted_text_color, small_font);
        draw_line(context, split + 18, 24, split + 18, client.bottom - 24,
            border_color);
        EndPaint(window, &paint);
        return 0;
    }
    return DefWindowProcW(window, message, w_param, l_param);
}

void show_calculator_window(HWND owner)
{
    if (calculator_window != nullptr)
    {
        ShowWindow(calculator_window, SW_SHOW);
        SetForegroundWindow(calculator_window);
        return;
    }
    static bool class_registered = false;
    if (!class_registered)
    {
        WNDCLASSEXW window_class{};
        window_class.cbSize = sizeof(window_class);
        window_class.lpfnWndProc = calculator_window_procedure;
        window_class.hInstance = GetModuleHandleW(nullptr);
        window_class.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        window_class.hbrBackground = nullptr;
        window_class.lpszClassName = calculator_window_class_name;
        if (RegisterClassExW(&window_class) == 0 &&
            GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        {
            MessageBoxW(owner, L"Не удалось зарегистрировать окно калькулятора.",
                L"Калькулятор", MB_OK | MB_ICONERROR);
            return;
        }
        class_registered = true;
    }
    RECT owner_rect{};
    GetWindowRect(owner, &owner_rect);
    calculator_window = CreateWindowExW(WS_EX_TOOLWINDOW,
        calculator_window_class_name,
        localized_text(L"Bonderium — калькулятор и блокнот",
            L"Bonderium — Calculator and Notebook"), WS_OVERLAPPEDWINDOW,
        owner_rect.left + 40, owner_rect.top + 40, 1240, 820,
        owner, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (calculator_window == nullptr)
    {
        MessageBoxW(owner, L"Не удалось открыть окно калькулятора.",
            L"Калькулятор", MB_OK | MB_ICONERROR);
        return;
    }
    ShowWindow(calculator_window, SW_SHOW);
    UpdateWindow(calculator_window);
}

bool point_in_lasso(POINT point)
{
    bool inside = false;
    for (std::size_t index = 0, previous = lasso_points.size() - 1;
         index < lasso_points.size(); previous = index++)
    {
        const POINT& first = lasso_points[index];
        const POINT& second = lasso_points[previous];
        if ((first.y > point.y) != (second.y > point.y))
        {
            const double crossing_x = first.x +
                static_cast<double>(second.x - first.x) *
                    (point.y - first.y) / (second.y - first.y);
            if (point.x < crossing_x)
            {
                inside = !inside;
            }
        }
    }
    return inside;
}

void finish_lasso_selection(HWND window, const RECT& client_area)
{
    if (lasso_points.size() < 3)
    {
        lasso_points.clear();
        const RECT area = scene_area(client_area);
        InvalidateRect(window, &area, FALSE);
        return;
    }
    selected_particles.clear();
    selected_molecule_id = 0;
    const auto& particles = simulation_engine.particles();
    for (std::size_t index = 0; index < particles.size(); ++index)
    {
        POINT projected{};
        double depth = 0.0;
        if (world_to_screen(client_area, particles[index].position,
                projected, depth) && point_in_lasso(projected))
        {
            selected_particles.push_back(index);
        }
    }
    if (!selected_particles.empty())
    {
        selected_molecule_id =
            static_cast<std::uint64_t>(selected_particles.back() + 1);
    }
    lasso_points.clear();
    invalidate_simulation_ui(window, false);
}

void add_constant_force_to_selection(HWND window)
{
    const std::vector<std::size_t> selection = current_selection();
    if (selection.empty())
    {
        MessageBoxW(window, L"Выберите атомы, к которым нужно добавить силу.",
            L"Постоянная сила", MB_OK | MB_ICONINFORMATION);
        return;
    }
    InputDialogState dialog;
    dialog.title = L"Добавить постоянную силу";
    dialog.field_count = 3;
    dialog.labels[0] = L"Добавочная сила по X (−100…100):";
    dialog.labels[1] = L"Добавочная сила по Y (−100…100):";
    dialog.labels[2] = L"Добавочная сила по Z (−100…100):";
    for (std::size_t index = 0; index < 3; ++index)
    {
        std::swprintf(dialog.values[index], std::size(dialog.values[index]),
            L"0");
    }
    if (!show_input_dialog(window, dialog))
    {
        return;
    }
    Vec3 increment{};
    if (!parse_input_number(dialog.values[0], increment.x) ||
        !parse_input_number(dialog.values[1], increment.y) ||
        !parse_input_number(dialog.values[2], increment.z) ||
        std::abs(increment.x) > 100.0 ||
        std::abs(increment.y) > 100.0 ||
        std::abs(increment.z) > 100.0)
    {
        MessageBoxW(window,
            L"Каждая компонента должна быть числом от −100 до 100.",
            L"Некорректная сила", MB_OK | MB_ICONWARNING);
        return;
    }
    for (const std::size_t index : selection)
    {
        const Vec3 force = simulation_engine.particles()[index].external_force +
            increment;
        if (!simulation_engine.set_external_force(
                index, limit_interaction_force(force)))
        {
            MessageBoxW(window, L"Не удалось сохранить постоянную силу.",
                L"Ошибка симуляции", MB_OK | MB_ICONERROR);
            return;
        }
    }
    invalidate_simulation_ui(window, true);
}

void clear_constant_force_from_selection(HWND window)
{
    const std::vector<std::size_t> selection = current_selection();
    if (selection.empty())
    {
        MessageBoxW(window, L"Выберите атомы, с которых нужно снять силу.",
            L"Постоянная сила", MB_OK | MB_ICONINFORMATION);
        return;
    }
    for (const std::size_t index : selection)
    {
        if (!simulation_engine.set_external_force(index, Vec3{}))
        {
            MessageBoxW(window, L"Не удалось снять постоянную силу.",
                L"Ошибка симуляции", MB_OK | MB_ICONERROR);
            return;
        }
    }
    invalidate_simulation_ui(window, true);
}

void reset_selection_after_deletion()
{
    selected_particles.clear();
    selected_molecule_id = 0;
    pending_bond_molecule_id = 0;
    chart_particle_indices.clear();
    chart_sample_count = 0;
    chart_next_sample = 0;
    chart_last_recorded_step = simulation_engine.metrics().steps;
    chart_selection_initialized = false;
    particle_trails.clear();
}

bool record_undo_state(HWND window)
{
    constexpr std::uint64_t estimated_bytes_per_particle = 512;
    constexpr std::uint64_t maximum_undo_snapshot_bytes =
        64ULL * 1024 * 1024;
    const std::uint64_t particle_count =
        static_cast<std::uint64_t>(simulation_engine.particles().size());
    const std::uint64_t estimated_bytes =
        particle_count > maximum_undo_snapshot_bytes /
                estimated_bytes_per_particle
            ? maximum_undo_snapshot_bytes + 1
            : particle_count * estimated_bytes_per_particle;
    if (estimated_bytes > maximum_undo_snapshot_bytes)
    {
        const int choice = MessageBoxW(window,
            localized_text(
                L"Снимок отмены для такой большой сцены может занять много "
                L"памяти. Продолжить действие без возможности отмены?",
                L"Undo for this large scene may use substantial memory. "
                L"Continue without undo?"),
            L"Bonderium", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2);
        if (choice != IDYES)
        {
            return false;
        }
        undo_history.clear();
        return true;
    }

    try
    {
        undo_history.push_back(simulation_engine);
    }
    catch (const std::bad_alloc&)
    {
        MessageBoxW(window,
            localized_text(L"Недостаточно памяти для сохранения действия.",
                L"Not enough memory to save this action."),
            L"Bonderium", MB_OK | MB_ICONERROR);
        return false;
    }
    if (undo_history.size() > maximum_undo_states)
    {
        undo_history.erase(undo_history.begin());
    }
    return true;
}

void undo_last_action(HWND window)
{
    if (undo_history.empty())
    {
        MessageBoxW(window,
            localized_text(L"Нет действий для отмены.",
                L"There are no actions to undo."),
            L"Undo", MB_OK | MB_ICONINFORMATION);
        return;
    }
    set_simulation_running(window, false);
    simulation_engine = std::move(undo_history.back());
    undo_history.pop_back();
    reset_selection_after_deletion();
    transient_force_indices_since_snapshot.clear();
    invalidate_simulation_ui(window, true);
}

void remove_selected_particles(HWND window)
{
    const std::vector<std::size_t> removal = current_selection();
    if (removal.empty())
    {
        MessageBoxW(window, L"Сначала выделите частицы для удаления.",
            L"Удаление частиц", MB_OK | MB_ICONINFORMATION);
        return;
    }
    stop_molecule_interaction(window);
    stop_scenario(window);
    scenario_steps.clear();
    if (!record_undo_state(window))
    {
        return;
    }
    if (!simulation_engine.remove_particles(removal))
    {
        MessageBoxW(window, L"Не удалось удалить выбранные частицы.",
            L"Ошибка симуляции", MB_OK | MB_ICONERROR);
        return;
    }
    reset_selection_after_deletion();
    invalidate_simulation_ui(window, true);
}

void delete_all_particles(HWND window)
{
    if (simulation_engine.particles().empty())
    {
        return;
    }
    if (MessageBoxW(window,
            L"Удалить все частицы? Стены останутся на сцене.",
            L"Удалить все частицы",
            MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
    {
        return;
    }
    set_simulation_running(window, false);
    stop_molecule_interaction(window);
    stop_scenario(window);
    scenario_steps.clear();
    std::vector<std::size_t> removal;
    removal.reserve(simulation_engine.particles().size());
    for (std::size_t index = 0;
         index < simulation_engine.particles().size(); ++index)
    {
        removal.push_back(index);
    }
    if (!record_undo_state(window))
    {
        return;
    }
    if (!simulation_engine.remove_particles(removal))
    {
        MessageBoxW(window, L"Не удалось удалить частицы.",
            L"Ошибка симуляции", MB_OK | MB_ICONERROR);
        return;
    }
    reset_selection_after_deletion();
    invalidate_simulation_ui(window, true);
}

void clear_entire_world(HWND window)
{
    if (MessageBoxW(window,
            L"Удалить все частицы, связи, стены и записанные графики?",
            L"Очистить мир",
            MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
    {
        return;
    }
    stop_molecule_interaction(window);
    set_simulation_running(window, false);
    scenario_steps.clear();
    simulation_engine.clear();
    reset_selection_after_deletion();
    chart_samples.clear();
    chart_recording = false;
    particle_trails.clear();
    invalidate_simulation_ui(window, true);
}

void show_object_management_menu(HWND window)
{
    HMENU menu = CreatePopupMenu();
    if (menu == nullptr)
    {
        MessageBoxW(window, L"Не удалось открыть меню удаления.",
            L"Объекты", MB_OK | MB_ICONERROR);
        return;
    }
    const bool ready =
        AppendMenuW(menu, MF_STRING, menu_delete_selected_particles,
            L"Удалить выделенные частицы") &&
        AppendMenuW(menu, MF_STRING, menu_delete_all_particles,
            L"Удалить все частицы") &&
        AppendMenuW(menu, MF_STRING, menu_delete_all_walls,
            L"Удалить все стены") &&
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr) &&
        AppendMenuW(menu, MF_STRING, menu_clear_world,
            L"Очистить весь мир…");
    if (!ready)
    {
        DestroyMenu(menu);
        MessageBoxW(window, L"Не удалось создать меню удаления.",
            L"Объекты", MB_OK | MB_ICONERROR);
        return;
    }
    RECT client_area{};
    GetClientRect(window, &client_area);
    const RECT button = tools_panel_button_area(client_area, 13);
    POINT position{button.left, button.bottom};
    ClientToScreen(window, &position);
    SetForegroundWindow(window);
    const UINT command = TrackPopupMenu(menu,
        TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON,
        position.x, position.y, 0, window, nullptr);
    DestroyMenu(menu);
    if (command == menu_delete_selected_particles)
    {
        remove_selected_particles(window);
    }
    else if (command == menu_delete_all_particles)
    {
        delete_all_particles(window);
    }
    else if (command == menu_delete_all_walls)
    {
        if (!simulation_engine.walls().empty() &&
            MessageBoxW(window, L"Удалить все стены?", L"Удалить стены",
                MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES)
        {
            simulation_engine.clear_walls();
            invalidate_simulation_ui(window, true);
        }
    }
    else if (command == menu_clear_world)
    {
        clear_entire_world(window);
    }
}

std::vector<std::size_t> experiment_targets()
{
    std::vector<std::size_t> targets = current_selection();
    if (!targets.empty())
    {
        return targets;
    }
    targets.resize(simulation_engine.particles().size());
    for (std::size_t index = 0; index < targets.size(); ++index)
    {
        targets[index] = index;
    }
    return targets;
}

bool initialize_thermal_velocities(
    const std::vector<std::size_t>& targets, double temperature)
{
    std::vector<std::size_t> movable;
    for (const std::size_t index : targets)
    {
        if (index < simulation_engine.particles().size() &&
            !simulation_engine.particles()[index].fixed)
        {
            movable.push_back(index);
        }
    }
    if (movable.empty())
    {
        return false;
    }
    if (temperature == 0.0)
    {
        for (const std::size_t index : movable)
        {
            simulation_engine.set_velocity(index, {});
        }
        return true;
    }

    static std::mt19937_64 generator(
        static_cast<std::uint64_t>(GetTickCount64()) ^
        static_cast<std::uint64_t>(GetCurrentProcessId()));
    Vec3 momentum{};
    double total_mass = 0.0;
    for (const std::size_t index : movable)
    {
        const simulation::Particle& particle =
            simulation_engine.particles()[index];
        const double standard_deviation =
            std::sqrt(temperature / particle.mass);
        std::normal_distribution<double> distribution(
            0.0, standard_deviation);
        const Vec3 velocity{
            distribution(generator), distribution(generator),
            simulation_engine.config().two_dimensional
                ? 0.0 : distribution(generator)};
        if (!simulation_engine.set_velocity(index, velocity))
        {
            return false;
        }
        momentum = momentum + velocity * particle.mass;
        total_mass += particle.mass;
    }
    if (movable.size() > 1 && total_mass > 0.0)
    {
        const Vec3 center_velocity = momentum * (1.0 / total_mass);
        for (const std::size_t index : movable)
        {
            const Vec3 velocity =
                simulation_engine.particles()[index].velocity -
                center_velocity;
            if (!simulation_engine.set_velocity(index, velocity))
            {
                return false;
            }
        }
    }

    double kinetic_energy = 0.0;
    for (const std::size_t index : movable)
    {
        const simulation::Particle& particle =
            simulation_engine.particles()[index];
        kinetic_energy += 0.5 * particle.mass *
            dot(particle.velocity, particle.velocity);
    }
    const int dimensions =
        simulation_engine.config().two_dimensional ? 2 : 3;
    const std::size_t degrees_of_freedom =
        static_cast<std::size_t>(dimensions) * movable.size();
    if (kinetic_energy <= 0.0 || degrees_of_freedom == 0)
    {
        return false;
    }
    const double scale = std::sqrt(
        temperature * static_cast<double>(degrees_of_freedom) /
        (2.0 * kinetic_energy));
    for (const std::size_t index : movable)
    {
        const Vec3 velocity =
            simulation_engine.particles()[index].velocity * scale;
        if (!simulation_engine.set_velocity(index, velocity))
        {
            return false;
        }
    }
    return true;
}

void apply_selected_element_to_particles(HWND window)
{
    const std::vector<std::size_t> selection = current_selection();
    if (selection.empty())
    {
        MessageBoxW(window, L"Сначала выберите одну или несколько частиц.",
            L"Элемент", MB_OK | MB_ICONINFORMATION);
        return;
    }
    for (const std::size_t index : selection)
    {
        const simulation::Particle particle =
            simulation_engine.particles()[index];
        if (!configure_particle_element(index, selected_element_number,
                particle.charge, particle.fixed))
        {
            MessageBoxW(window, L"Не удалось назначить элемент частице.",
                L"Ошибка симуляции", MB_OK | MB_ICONERROR);
            return;
        }
    }
    invalidate_simulation_ui(window, true);
}

void edit_selected_particle_parameters(HWND window)
{
    const std::vector<std::size_t> selection = current_selection();
    if (selection.empty())
    {
        MessageBoxW(window, L"Сначала выберите одну или несколько частиц.",
            L"Параметры частицы", MB_OK | MB_ICONINFORMATION);
        return;
    }
    const simulation::Particle& first =
        simulation_engine.particles()[selection.front()];
    InputDialogState dialog;
    dialog.title = L"Параметры выбранных частиц";
    dialog.field_count = 4;
    dialog.labels[0] = L"Масса модели (0,001–10000):";
    dialog.labels[1] = L"Заряд (-100…100):";
    dialog.labels[2] = L"Параметр sigma (0,01–100):";
    dialog.labels[3] = L"Параметр epsilon (0–100):";
    std::swprintf(dialog.values[0], std::size(dialog.values[0]), L"%.6g",
        first.mass);
    std::swprintf(dialog.values[1], std::size(dialog.values[1]), L"%.6g",
        first.charge);
    std::swprintf(dialog.values[2], std::size(dialog.values[2]), L"%.6g",
        first.sigma);
    std::swprintf(dialog.values[3], std::size(dialog.values[3]), L"%.6g",
        first.epsilon);
    if (!show_input_dialog(window, dialog))
    {
        return;
    }
    double mass = 0.0;
    double charge = 0.0;
    double sigma = 0.0;
    double epsilon = 0.0;
    if (!parse_input_number(dialog.values[0], mass) ||
        mass < 0.001 || mass > 10000.0 ||
        !parse_input_number(dialog.values[1], charge) ||
        std::abs(charge) > 100.0 ||
        !parse_input_number(dialog.values[2], sigma) ||
        sigma < 0.01 || sigma > 100.0 ||
        !parse_input_number(dialog.values[3], epsilon) ||
        epsilon < 0.0 || epsilon > 100.0)
    {
        MessageBoxW(window, L"Проверьте диапазоны параметров модели.",
            L"Некорректные параметры", MB_OK | MB_ICONWARNING);
        return;
    }
    for (const std::size_t index : selection)
    {
        const simulation::Particle particle =
            simulation_engine.particles()[index];
        if (!simulation_engine.set_particle_properties(index, mass, charge,
                sigma, epsilon, particle.fixed))
        {
            MessageBoxW(window, L"Не удалось обновить параметры частицы.",
                L"Ошибка симуляции", MB_OK | MB_ICONERROR);
            return;
        }
    }
    simulation_engine.invalidate_forces();
    invalidate_simulation_ui(window, true);
}

void thermalize_experiment_particles(HWND window)
{
    const std::vector<std::size_t> targets = experiment_targets();
    if (targets.empty())
    {
        MessageBoxW(window, L"В сцене пока нет частиц.",
            L"Тепловой импульс", MB_OK | MB_ICONINFORMATION);
        return;
    }
    InputDialogState dialog;
    dialog.title = L"Тепловая подготовка";
    dialog.field_count = 1;
    dialog.labels[0] = L"Целевая температура модели (0–1000000):";
    std::swprintf(dialog.values[0], std::size(dialog.values[0]), L"1.0");
    if (!show_input_dialog(window, dialog))
    {
        return;
    }
    double temperature = 0.0;
    if (!parse_input_number(dialog.values[0], temperature) ||
        temperature < 0.0 || temperature > 1000000.0)
    {
        MessageBoxW(window, L"Укажите температуру модели от 0 до 1000000.",
            L"Некорректная температура", MB_OK | MB_ICONWARNING);
        return;
    }
    if (!initialize_thermal_velocities(targets, temperature))
    {
        MessageBoxW(window, L"Не удалось задать скорости. "
            L"Проверьте, что выбраны подвижные частицы.",
            L"Тепловая подготовка", MB_OK | MB_ICONWARNING);
        return;
    }
    invalidate_simulation_ui(window, true);
}

void reset_experiment_velocities(HWND window)
{
    const std::vector<std::size_t> targets = experiment_targets();
    if (targets.empty())
    {
        MessageBoxW(window, L"В сцене пока нет частиц.",
            L"Сброс скоростей", MB_OK | MB_ICONINFORMATION);
        return;
    }
    for (const std::size_t index : targets)
    {
        if (!simulation_engine.set_velocity(index, {}))
        {
            MessageBoxW(window, L"Не удалось обнулить скорость частицы.",
                L"Ошибка симуляции", MB_OK | MB_ICONERROR);
            return;
        }
    }
    invalidate_simulation_ui(window, true);
}

void invert_experiment_charges(HWND window)
{
    const std::vector<std::size_t> selection = current_selection();
    if (selection.empty())
    {
        MessageBoxW(window, L"Выберите частицы, заряд которых нужно изменить.",
            L"Заряды", MB_OK | MB_ICONINFORMATION);
        return;
    }
    for (const std::size_t index : selection)
    {
        if (!simulation_engine.set_charge(
                index, -simulation_engine.particles()[index].charge))
        {
            MessageBoxW(window, L"Не удалось изменить заряд частицы.",
                L"Ошибка симуляции", MB_OK | MB_ICONERROR);
            return;
        }
    }
    simulation_engine.invalidate_forces();
    invalidate_simulation_ui(window, true);
}

void create_gas_sample(HWND window)
{
    constexpr std::size_t particle_count = 64;
    if (!ram_budget_allows_molecule(window, particle_count))
    {
        return;
    }
    const elements::Element* element =
        elements::find(selected_element_number);
    if (element == nullptr)
    {
        MessageBoxW(window, L"Выбранный элемент недоступен.",
            L"Образец газа", MB_OK | MB_ICONERROR);
        return;
    }
    if (!record_undo_state(window))
    {
        return;
    }
    particle_trails.clear();
    const double spacing = (std::max)(1.0,
        element_model_sigma(*element) * 1.5);
    const int side = simulation_engine.config().two_dimensional ? 8 : 4;
    const std::size_t first = simulation_engine.particles().size();
    for (int z = 0; z < (simulation_engine.config().two_dimensional ? 1 : 4);
         ++z)
    {
        for (int y = 0; y < side; ++y)
        {
            for (int x = 0; x < side; ++x)
            {
                const Vec3 position{
                    camera_state.target.x +
                        (x - (side - 1) * 0.5) * spacing,
                    camera_state.target.y +
                        (y - (side - 1) * 0.5) * spacing,
                    simulation_engine.config().two_dimensional ? 0.0 :
                        camera_state.target.z +
                            (z - 1.5) * spacing};
                const std::size_t index =
                    simulation_engine.add_particle(position);
                if (!configure_particle_element(index, selected_element_number))
                {
                    MessageBoxW(window,
                        L"Не удалось создать полный образец газа.",
                        L"Ошибка симуляции", MB_OK | MB_ICONERROR);
                    return;
                }
            }
        }
    }
    selected_particles.clear();
    for (std::size_t index = first;
         index < simulation_engine.particles().size(); ++index)
    {
        selected_particles.push_back(index);
    }
    selected_molecule_id = static_cast<std::uint64_t>(
        simulation_engine.particles().size());
    if (!initialize_thermal_velocities(selected_particles, 1.0))
    {
        MessageBoxW(window, L"Образец создан, но не удалось задать "
            L"начальные скорости.",
            L"Образец газа", MB_OK | MB_ICONWARNING);
    }
    invalidate_simulation_ui(window, true);
}

void create_ionic_pair_sample(HWND window)
{
    if (!ram_budget_allows_molecule(window, 2))
    {
        return;
    }
    const elements::Element* element =
        elements::find(selected_element_number);
    if (element == nullptr)
    {
        MessageBoxW(window, L"Выбранный элемент недоступен.",
            L"Ионная пара", MB_OK | MB_ICONERROR);
        return;
    }
    if (!record_undo_state(window))
    {
        return;
    }
    particle_trails.clear();
    const double separation = (std::max)(1.5,
        element_model_sigma(*element) * 1.5);
    const double center_z = simulation_engine.config().two_dimensional
        ? 0.0 : camera_state.target.z;
    const std::size_t first = simulation_engine.add_particle(Vec3{
        camera_state.target.x - separation * 0.5,
        camera_state.target.y, center_z});
    const std::size_t second = simulation_engine.add_particle(Vec3{
        camera_state.target.x + separation * 0.5,
        camera_state.target.y, center_z});
    if (!configure_particle_element(first, selected_element_number, 1.0) ||
        !configure_particle_element(second, selected_element_number, -1.0))
    {
        MessageBoxW(window, L"Не удалось настроить ионную пару.",
            L"Ошибка симуляции", MB_OK | MB_ICONERROR);
        return;
    }
    selected_particles = {first, second};
    selected_molecule_id = static_cast<std::uint64_t>(second + 1);
    invalidate_simulation_ui(window, true);
}

void create_water_sample(HWND window)
{
    if (!ram_budget_allows_molecule(window, 3))
    {
        return;
    }
    if (!record_undo_state(window))
    {
        return;
    }
    particle_trails.clear();

    const double half_angle = 52.25 * pi / 180.0;
    const double center_x = camera_state.target.x + 5.0;
    const double center_y = camera_state.target.y;
    const double center_z = simulation_engine.config().two_dimensional
        ? 0.0 : camera_state.target.z;
    const std::size_t oxygen =
        simulation_engine.add_particle(Vec3{center_x, center_y, center_z});
    const std::size_t first_hydrogen = simulation_engine.add_particle(Vec3{
        center_x - std::sin(half_angle),
        center_y - std::cos(half_angle), center_z});
    const std::size_t second_hydrogen = simulation_engine.add_particle(Vec3{
        center_x + std::sin(half_angle),
        center_y - std::cos(half_angle), center_z});
    if (!configure_particle_element(oxygen, 8) ||
        !configure_particle_element(first_hydrogen, 1) ||
        !configure_particle_element(second_hydrogen, 1) ||
        !simulation_engine.set_charge(oxygen, -0.834) ||
        !simulation_engine.set_charge(first_hydrogen, 0.417) ||
        !simulation_engine.set_charge(second_hydrogen, 0.417))
    {
        MessageBoxW(window, L"Не удалось настроить модель молекулы воды.",
            L"Ошибка симуляции", MB_OK | MB_ICONERROR);
        return;
    }

    std::string error;
    const bool first_bond_added = simulation_engine.add_bond(
        simulation::Bond{oxygen, first_hydrogen, 1.0, 80.0}, error);
    const bool second_bond_added = first_bond_added &&
        simulation_engine.add_bond(
            simulation::Bond{oxygen, second_hydrogen, 1.0, 80.0}, error);
    if (!second_bond_added)
    {
        simulation_engine.remove_particles(
            {oxygen, first_hydrogen, second_hydrogen});
        const std::wstring message(error.begin(), error.end());
        MessageBoxW(window,
            message.empty() ? L"Не удалось создать связи молекулы воды."
                            : message.c_str(),
            L"Ошибка симуляции", MB_OK | MB_ICONERROR);
        return;
    }
    selected_particles = {oxygen, first_hydrogen, second_hydrogen};
    selected_molecule_id =
        static_cast<std::uint64_t>(second_hydrogen + 1);
    invalidate_simulation_ui(window, true);
}

void create_crystal_sample(HWND window)
{
    constexpr int three_dimensional_side = 4;
    const int side = simulation_engine.config().two_dimensional
        ? 6 : three_dimensional_side;
    const std::size_t particle_count = static_cast<std::size_t>(
        side * side * (simulation_engine.config().two_dimensional ? 1 : side));
    if (!ram_budget_allows_molecule(window, particle_count))
    {
        return;
    }
    if (!record_undo_state(window))
    {
        return;
    }
    particle_trails.clear();

    const elements::Element* sodium = elements::find(11);
    const elements::Element* chlorine = elements::find(17);
    if (sodium == nullptr || chlorine == nullptr)
    {
        MessageBoxW(window, L"Не удалось найти элементы Na и Cl.",
            L"Ошибка симуляции", MB_ICONERROR | MB_OK);
        return;
    }

    const double spacing = (std::max)(1.5,
        (element_model_sigma(*sodium) +
            element_model_sigma(*chlorine)) * 0.58);
    const double center_z = simulation_engine.config().two_dimensional
        ? 0.0 : camera_state.target.z;
    const std::size_t first = simulation_engine.particles().size();
    for (int z = 0;
         z < (simulation_engine.config().two_dimensional ? 1 : side); ++z)
    {
        for (int y = 0; y < side; ++y)
        {
            for (int x = 0; x < side; ++x)
            {
                const int atomic_number = (x + y + z) % 2 == 0 ? 11 : 17;
                const std::size_t particle =
                    simulation_engine.add_particle(Vec3{
                        camera_state.target.x + 12.0 +
                            (x - (side - 1) * 0.5) * spacing,
                        camera_state.target.y +
                            (y - (side - 1) * 0.5) * spacing,
                        simulation_engine.config().two_dimensional
                            ? 0.0 : center_z +
                                (z - (side - 1) * 0.5) * spacing});
                const double charge = atomic_number == 11 ? 1.0 : -1.0;
                if (!configure_particle_element(
                        particle, atomic_number, charge))
                {
                    MessageBoxW(window,
                        L"Не удалось настроить образец кристалла NaCl.",
                        L"Ошибка симуляции", MB_OK | MB_ICONERROR);
                    return;
                }
            }
        }
    }

    selected_particles.clear();
    for (std::size_t index = first;
         index < simulation_engine.particles().size(); ++index)
    {
        selected_particles.push_back(index);
    }
    selected_molecule_id = static_cast<std::uint64_t>(
        simulation_engine.particles().size());
    invalidate_simulation_ui(window, true);
}

void configure_square_lattice(HWND window)
{
    InputDialogState dialog;
    dialog.title = L"Квадратная решётка";
    dialog.field_count = 1;
    dialog.labels[0] = L"Количество молекул (1–10000):";
    std::swprintf(dialog.values[0],
        sizeof(dialog.values[0]) / sizeof(dialog.values[0][0]), L"%llu",
        static_cast<unsigned long long>(square_lattice_count));
    if (!show_input_dialog(window, dialog))
    {
        return;
    }
    wchar_t* end = nullptr;
    const unsigned long long count =
        std::wcstoull(dialog.values[0], &end, 10);
    if (end == dialog.values[0] || *end != L'\0' ||
        count == 0 || count > 10000)
    {
        MessageBoxW(window, L"Укажите целое число от 1 до 10000.",
            L"Некорректное количество", MB_OK | MB_ICONWARNING);
        return;
    }
    square_lattice_count = static_cast<std::size_t>(count);
    square_lattice_for_scenario = false;
    molecular_tool = MolecularTool::square_lattice;
    molecule_tool_active = false;
    bond_tool_active = false;
    invalidate_simulation_ui(window, true);
}

void add_scenario_step(HWND window)
{
    const std::vector<std::size_t> targets = current_selection();
    if (targets.empty())
    {
        MessageBoxW(window,
            L"Выберите молекулы, на которые будет действовать сила.",
            L"Конструктор сценария", MB_OK | MB_ICONINFORMATION);
        return;
    }
    InputDialogState dialog;
    dialog.title = L"Шаг сценария: сила";
    dialog.field_count = 4;
    dialog.labels[0] = L"Длительность шага, секунд (0.01–3600):";
    dialog.labels[1] = L"Сила по X (-200…200):";
    dialog.labels[2] = L"Сила по Y (-200…200):";
    dialog.labels[3] = L"Сила по Z (-200…200):";
    std::swprintf(dialog.values[0],
        sizeof(dialog.values[0]) / sizeof(dialog.values[0][0]), L"1.0");
    for (std::size_t index = 1; index < dialog.field_count; ++index)
    {
        std::swprintf(dialog.values[index],
            sizeof(dialog.values[index]) / sizeof(dialog.values[index][0]),
            L"0");
    }
    if (!show_input_dialog(window, dialog))
    {
        return;
    }
    double duration = 0.0;
    Vec3 force{};
    if (!parse_input_number(dialog.values[0], duration) ||
        duration < 0.01 || duration > 3600.0 ||
        !parse_input_number(dialog.values[1], force.x) ||
        !parse_input_number(dialog.values[2], force.y) ||
        !parse_input_number(dialog.values[3], force.z) ||
        std::abs(force.x) > maximum_interaction_force ||
        std::abs(force.y) > maximum_interaction_force ||
        std::abs(force.z) > maximum_interaction_force)
    {
        MessageBoxW(window,
            L"Проверьте длительность и компоненты силы. "
            L"Длительность: 0.01–3600 секунд, каждая компонента: ±200.",
            L"Некорректный шаг сценария", MB_OK | MB_ICONWARNING);
        return;
    }
    ScenarioStep step;
    step.action = ScenarioAction::apply_force;
    step.duration_seconds = duration;
    step.force = force;
    step.targets = targets;
    scenario_steps.push_back(std::move(step));
    invalidate_simulation_ui(window, false);
}

bool create_square_lattice(HWND window, std::size_t count,
    Vec3 start, Vec3 end)
{
    if (!ram_budget_allows_molecule(window, count))
    {
        return false;
    }
    const double dx = end.x - start.x;
    const double dy = end.y - start.y;
    const double side = (std::max)(std::abs(dx), std::abs(dy));
    if (side < 0.1)
    {
        return false;
    }
    const std::size_t columns = static_cast<std::size_t>(
        std::ceil(std::sqrt(static_cast<double>(count))));
    const std::size_t rows = (count + columns - 1) / columns;
    const double spacing = side /
        static_cast<double>((std::max)(columns, rows));
    const double minimum_spacing = 2.0 *
        element_display_radius(selected_element_number);
    if (count > 1 && spacing < minimum_spacing)
    {
        MessageBoxW(window,
            L"Клетки решётки слишком тесные для выбранного элемента. "
            L"Нарисуйте квадрат больше или уменьшите число частиц.",
            L"Частицы пересекаются", MB_OK | MB_ICONWARNING);
        return false;
    }
    const double end_x = start.x + (dx < 0.0 ? -side : side);
    const double end_y = start.y + (dy < 0.0 ? -side : side);
    const double center_x = (start.x + end_x) * 0.5;
    const double center_y = (start.y + end_y) * 0.5;
    const double start_x = center_x -
        spacing * static_cast<double>(columns - 1) * 0.5;
    const double start_y = center_y -
        spacing * static_cast<double>(rows - 1) * 0.5;
    const std::size_t initial_particle_count =
        simulation_engine.particles().size();
    if (!record_undo_state(window))
    {
        return false;
    }
    for (std::size_t index = 0; index < count; ++index)
    {
        const std::size_t column = index % columns;
        const std::size_t row = index / columns;
        const Vec3 position{
            start_x + static_cast<double>(column) * spacing,
            start_y + static_cast<double>(row) * spacing,
            start.z};
        const std::size_t particle_index =
            simulation_engine.add_particle(position);
        if (!configure_particle_element(
                particle_index, selected_element_number))
        {
            const std::size_t added =
                simulation_engine.particles().size() -
                initial_particle_count;
            wchar_t message[160]{};
            std::swprintf(message, sizeof(message) / sizeof(message[0]),
                L"Не удалось настроить молекулу. Добавлено частиц: %llu из %llu.",
                static_cast<unsigned long long>(added),
                static_cast<unsigned long long>(count));
            MessageBoxW(window, message, L"Ошибка симуляции",
                MB_OK | MB_ICONERROR);
            return false;
        }
    }
    selected_particles.clear();
    selected_molecule_id = static_cast<std::uint64_t>(
        simulation_engine.particles().size());
    return true;
}

void configure_scenario_lattice(HWND window)
{
    InputDialogState dialog;
    dialog.title = L"Шаг сценария: решётка";
    dialog.field_count = 2;
    dialog.labels[0] = L"Количество молекул (1–10000):";
    dialog.labels[1] = L"Задержка шага, секунд (0.01–3600):";
    std::swprintf(dialog.values[0],
        sizeof(dialog.values[0]) / sizeof(dialog.values[0][0]), L"%llu",
        static_cast<unsigned long long>(square_lattice_count));
    std::swprintf(dialog.values[1],
        sizeof(dialog.values[1]) / sizeof(dialog.values[1][0]), L"1.0");
    if (!show_input_dialog(window, dialog))
    {
        return;
    }
    wchar_t* end = nullptr;
    const unsigned long long count =
        std::wcstoull(dialog.values[0], &end, 10);
    double duration = 0.0;
    if (end == dialog.values[0] || *end != L'\0' ||
        count == 0 || count > 10000 ||
        !parse_input_number(dialog.values[1], duration) ||
        duration < 0.01 || duration > 3600.0)
    {
        MessageBoxW(window,
            L"Количество должно быть 1–10000, задержка — 0.01–3600 секунд.",
            L"Некорректный шаблон", MB_OK | MB_ICONWARNING);
        return;
    }
    square_lattice_count = static_cast<std::size_t>(count);
    pending_lattice_duration = duration;
    square_lattice_for_scenario = true;
    molecular_tool = MolecularTool::square_lattice;
    molecule_tool_active = false;
    bond_tool_active = false;
    invalidate_simulation_ui(window, true);
}

void show_scenario_step_menu(HWND window)
{
    HMENU menu = CreatePopupMenu();
    if (menu == nullptr)
    {
        MessageBoxW(window, L"Не удалось открыть меню сценария.",
            L"Конструктор сценария", MB_OK | MB_ICONERROR);
        return;
    }
    const bool menu_ready =
        AppendMenuW(menu, MF_STRING, menu_scenario_force_step,
            L"Шаг с внешней силой") &&
        AppendMenuW(menu, MF_STRING, menu_scenario_lattice_step,
            L"Шаг создания решётки");
    if (!menu_ready)
    {
        DestroyMenu(menu);
        MessageBoxW(window, L"Не удалось создать меню сценария.",
            L"Конструктор сценария", MB_OK | MB_ICONERROR);
        return;
    }
    RECT client_area{};
    GetClientRect(window, &client_area);
    const RECT button = tools_panel_button_area(client_area, 3);
    POINT menu_position{button.left, button.bottom};
    ClientToScreen(window, &menu_position);
    SetForegroundWindow(window);
    const UINT command = TrackPopupMenu(menu,
        TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON,
        menu_position.x, menu_position.y, 0, window, nullptr);
    DestroyMenu(menu);
    if (command == menu_scenario_force_step)
    {
        add_scenario_step(window);
    }
    else if (command == menu_scenario_lattice_step)
    {
        configure_scenario_lattice(window);
    }
}

void update_scenario(HWND window, double elapsed)
{
    if (!scenario_running)
    {
        return;
    }
    scenario_elapsed_seconds += elapsed;
    double step_end = 0.0;
    std::size_t next_step = scenario_steps.size();
    for (std::size_t index = 0; index < scenario_steps.size(); ++index)
    {
        step_end += scenario_steps[index].duration_seconds;
        if (scenario_elapsed_seconds < step_end)
        {
            next_step = index;
            break;
        }
    }
    if (next_step == active_scenario_step)
    {
        return;
    }
    if (active_scenario_step < scenario_steps.size() &&
        scenario_steps[active_scenario_step].action ==
            ScenarioAction::apply_force)
    {
        for (const std::size_t target :
            scenario_steps[active_scenario_step].targets)
        {
            if (target < simulation_engine.particles().size() &&
                !set_tracked_transient_force(target, Vec3{}))
            {
                MessageBoxW(window,
                    L"Не удалось переключить силу сценария.",
                    L"Ошибка сценария", MB_OK | MB_ICONERROR);
                stop_scenario(window);
                return;
            }
        }
    }
    for (std::size_t index = active_scenario_step + 1;
        index < next_step; ++index)
    {
        const ScenarioStep& skipped_step = scenario_steps[index];
        if (skipped_step.action == ScenarioAction::spawn_lattice &&
            !create_square_lattice(window, skipped_step.lattice_count,
                skipped_step.lattice_start, skipped_step.lattice_end))
        {
            stop_scenario(window);
            return;
        }
    }
    active_scenario_step = next_step;
    if (active_scenario_step >= scenario_steps.size())
    {
        scenario_running = false;
        scenario_elapsed_seconds = 0.0;
        active_scenario_step = static_cast<std::size_t>(-1);
        invalidate_simulation_ui(window, false);
        return;
    }
    const ScenarioStep& step = scenario_steps[active_scenario_step];
    if (step.action == ScenarioAction::spawn_lattice)
    {
        if (!create_square_lattice(window, step.lattice_count,
                step.lattice_start, step.lattice_end))
        {
            stop_scenario(window);
            return;
        }
    }
    else
    {
        for (const std::size_t target : step.targets)
        {
            if (target < simulation_engine.particles().size() &&
                !set_tracked_transient_force(target, step.force))
            {
                MessageBoxW(window,
                    L"Не удалось применить силу шага сценария.",
                    L"Ошибка сценария", MB_OK | MB_ICONERROR);
                stop_scenario(window);
                return;
            }
        }
    }
    invalidate_simulation_ui(window, false);
}

void stop_scenario(HWND window)
{
    bool release_failed = false;
    if (active_scenario_step < scenario_steps.size() &&
        scenario_steps[active_scenario_step].action ==
            ScenarioAction::apply_force)
    {
        for (const std::size_t target :
            scenario_steps[active_scenario_step].targets)
        {
            if (target < simulation_engine.particles().size() &&
                !set_tracked_transient_force(target, Vec3{}))
            {
                release_failed = true;
            }
        }
    }
    scenario_running = false;
    scenario_elapsed_seconds = 0.0;
    active_scenario_step = static_cast<std::size_t>(-1);
    if (release_failed)
    {
        MessageBoxW(window,
            L"Не удалось снять одну или несколько сил сценария.",
            L"Ошибка сценария", MB_OK | MB_ICONERROR);
    }
    invalidate_simulation_ui(window, false);
}

void toggle_scenario(HWND window)
{
    if (scenario_running)
    {
        stop_scenario(window);
    }
    else if (scenario_steps.empty())
    {
        MessageBoxW(window, L"Добавьте хотя бы один шаг сценария.",
            L"Конструктор сценария", MB_OK | MB_ICONINFORMATION);
    }
    else if (!simulation_running)
    {
        MessageBoxW(window, L"Сначала запустите симуляцию.",
            L"Конструктор сценария", MB_OK | MB_ICONINFORMATION);
    }
    else if (molecule_dragging)
    {
        MessageBoxW(window,
            L"Завершите взаимодействие с молекулой перед запуском сценария.",
            L"Конструктор сценария", MB_OK | MB_ICONINFORMATION);
    }
    else
    {
        scenario_running = true;
        scenario_elapsed_seconds = 0.0;
        active_scenario_step = static_cast<std::size_t>(-1);
    }
    invalidate_simulation_ui(window, false);
}

void clear_scenario(HWND window)
{
    stop_scenario(window);
    scenario_steps.clear();
    invalidate_simulation_ui(window, false);
}

bool place_square_lattice(HWND window)
{
    return create_square_lattice(window, square_lattice_count,
        square_lattice_start, square_lattice_end);
}

DWORD WINAPI simulation_step_worker(void* parameter)
{
    auto* context = static_cast<SimulationWorkerContext*>(parameter);
    if (!SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL))
    {
        context->succeeded = false;
        context->error =
            "Could not lower the background simulation worker priority.";
        context->finished.store(true, std::memory_order_release);
        return 0;
    }

    const auto started_at = std::chrono::steady_clock::now();
    try
    {
        context->succeeded = context->engine->step(context->error);
    }
    catch (const std::exception& exception)
    {
        try
        {
            context->error = exception.what();
        }
        catch (...)
        {
        }
    }
    catch (...)
    {
        try
        {
            context->error =
                "Unknown error while calculating a simulation step.";
        }
        catch (...)
        {
        }
    }
    context->elapsed_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - started_at).count();
    context->finished.store(true, std::memory_order_release);
    return 0;
}

void update_simulation(HWND window)
{
    const ULONGLONG now = GetTickCount64();
    const double elapsed = (std::min)(0.05,
        static_cast<double>(now - last_simulation_tick) / 1000.0);
    last_simulation_tick = now;
    const double time_step = simulation_engine.config().time_step;
    if (simulation_running)
    {
        const unsigned int maximum_steps_this_tick =
            static_cast<unsigned int>(std::ceil(
                maximum_catch_up_steps * time_flow_factor));
        simulation_time_accumulator = (std::min)(
            simulation_time_accumulator + elapsed * time_flow_factor,
            time_step * maximum_steps_this_tick);
    }
    else
    {
        simulation_time_accumulator = 0.0;
    }

    if (simulation_worker_handle != nullptr)
    {
        const DWORD wait_result =
            WaitForSingleObject(simulation_worker_handle, 0);
        if (wait_result == WAIT_TIMEOUT)
        {
            return;
        }
        if (wait_result != WAIT_OBJECT_0)
        {
            set_simulation_running(window, false);
            KillTimer(window, simulation_timer_id);
            MessageBoxW(window,
                L"The background simulation worker could not be collected.",
                L"Simulation error", MB_OK | MB_ICONERROR);
            return;
        }

        CloseHandle(simulation_worker_handle);
        simulation_worker_handle = nullptr;
        SimulationWorkerContext* context = simulation_worker_context;
        simulation_worker_context = nullptr;
        if (context == nullptr)
        {
            simulation_worker_discard_result = false;
            set_simulation_running(window, false);
            MessageBoxW(window,
                L"The background simulation worker returned no result.",
                L"Simulation error", MB_OK | MB_ICONERROR);
            return;
        }
        if (!context->finished.load(std::memory_order_acquire))
        {
            context->succeeded = false;
            context->error.clear();
        }
        const bool may_apply_result = simulation_running &&
            !simulation_worker_discard_result &&
            simulation_engine.simulation_revision() == context->source_revision &&
            simulation_engine.config() == context->source_config;
        simulation_worker_discard_result = false;
        if (context->succeeded && may_apply_result &&
            simulation_engine.transient_force_revision() !=
                context->source_transient_force_revision)
        {
            auto& completed_engine = *context->engine;
            const auto& latest_particles = simulation_engine.particles();
            std::sort(transient_force_indices_since_snapshot.begin(),
                transient_force_indices_since_snapshot.end());
            transient_force_indices_since_snapshot.erase(
                std::unique(transient_force_indices_since_snapshot.begin(),
                    transient_force_indices_since_snapshot.end()),
                transient_force_indices_since_snapshot.end());
            for (const std::size_t index :
                transient_force_indices_since_snapshot)
            {
                if (index >= latest_particles.size() ||
                    index >= completed_engine.particles().size() ||
                    !completed_engine.set_transient_force(index,
                        latest_particles[index].transient_force))
                {
                    context->succeeded = false;
                    context->error =
                        "Unable to apply the latest interaction force to the completed step.";
                    break;
                }
            }
        }
        if (context->succeeded && may_apply_result)
        {
            simulation_engine = std::move(*context->engine);
            telemetry.simulation_step_time_ms +=
                (context->elapsed_ms - telemetry.simulation_step_time_ms) *
                0.15;
            simulation_time_accumulator = (std::max)(
                0.0, simulation_time_accumulator - time_step);
            transient_force_indices_since_snapshot.clear();
            record_chart_sample();
            record_particle_trails();
        }
        else if (!context->succeeded)
        {
            set_simulation_running(window, false);
            const std::string error = context->error.empty()
                ? "The background simulation step failed."
                : context->error;
            const std::wstring message(error.begin(), error.end());
            MessageBoxW(window, message.c_str(),
                L"Simulation stopped — invalid state",
                MB_OK | MB_ICONERROR);
        }
        delete context;
    }

    if (!simulation_running)
    {
        if (simulation_worker_handle == nullptr)
        {
            KillTimer(window, simulation_timer_id);
        }
        return;
    }
    if (molecule_dragging && !update_interaction_force(window, false))
    {
        set_simulation_running(window, false);
        return;
    }
    if (simulation_time_accumulator >= time_step)
    {
        update_scenario(window, time_step);
        if (!ram_budget_allows_simulation_snapshot(window))
        {
            set_simulation_running(window, false);
            return;
        }
        auto* context = new (std::nothrow) SimulationWorkerContext;
        if (context == nullptr)
        {
            set_simulation_running(window, false);
            MessageBoxW(window,
                L"Not enough memory to start the simulation worker.",
                L"Simulation error", MB_OK | MB_ICONERROR);
            return;
        }
        try
        {
            context->source_revision = simulation_engine.simulation_revision();
            context->source_transient_force_revision =
                simulation_engine.transient_force_revision();
            context->source_config = simulation_engine.config();
            context->engine =
                std::make_unique<simulation::Engine>(simulation_engine);
            transient_force_indices_since_snapshot.clear();
        }
        catch (const std::exception& exception)
        {
            delete context;
            set_simulation_running(window, false);
            const std::wstring message(exception.what(),
                exception.what() + std::char_traits<char>::length(
                    exception.what()));
            MessageBoxW(window, message.c_str(),
                L"Simulation error", MB_OK | MB_ICONERROR);
            return;
        }

        simulation_worker_context = context;
        simulation_worker_discard_result = false;
        simulation_worker_handle = CreateThread(nullptr, 0,
            simulation_step_worker, context, 0, nullptr);
        if (simulation_worker_handle == nullptr)
        {
            const DWORD error = GetLastError();
            simulation_worker_context = nullptr;
            delete context;
            simulation_worker_discard_result = false;
            set_simulation_running(window, false);
            wchar_t message[128]{};
            std::swprintf(message, std::size(message),
                L"Could not start the simulation worker (Windows error %lu).",
                static_cast<unsigned long>(error));
            MessageBoxW(window, message, L"Simulation error",
                MB_OK | MB_ICONERROR);
            return;
        }
    }

    RECT client_area{};
    GetClientRect(window, &client_area);
    const RECT area = scene_area(client_area);
    InvalidateRect(window, &area, FALSE);
}

void adjust_selected_charge(HWND window, double delta)
{
    if (selected_molecule_id == 0 ||
        selected_molecule_id > simulation_engine.particles().size())
    {
        MessageBoxW(window, L"Select a molecule before changing its charge.",
            L"Bonderium", MB_OK | MB_ICONINFORMATION);
        return;
    }
    const std::size_t index =
        static_cast<std::size_t>(selected_molecule_id - 1);
    const double charge =
        simulation_engine.particles()[index].charge + delta;
    if (!simulation_engine.set_charge(index, charge))
    {
        MessageBoxW(window, L"Unable to update the selected molecule charge.",
            L"Bonderium", MB_OK | MB_ICONERROR);
        return;
    }
    invalidate_simulation_ui(window, true);
}

void adjust_target_temperature(HWND window, double delta)
{
    simulation_engine.config().target_temperature = (std::clamp)(
        simulation_engine.config().target_temperature + delta, 0.0, 10.0);
    simulation_engine.invalidate_forces();
    invalidate_simulation_ui(window, true);
}

void select_bond_endpoint(HWND window, POINT screen)
{
    RECT client_area{};
    GetClientRect(window, &client_area);
    const std::uint64_t molecule_id = pick_molecule(client_area, screen);
    if (molecule_id == 0)
    {
        return;
    }
    selected_molecule_id = molecule_id;
    if (pending_bond_molecule_id == 0)
    {
        pending_bond_molecule_id = molecule_id;
        invalidate_simulation_ui(window, false);
        return;
    }
    if (pending_bond_molecule_id == molecule_id)
    {
        pending_bond_molecule_id = 0;
        invalidate_simulation_ui(window, false);
        return;
    }

    const std::size_t first =
        static_cast<std::size_t>(pending_bond_molecule_id - 1);
    const std::size_t second = static_cast<std::size_t>(molecule_id - 1);
    const auto& particles = simulation_engine.particles();
    const Vec3 displacement =
        particles[first].position - particles[second].position;
    const double equilibrium_length = std::sqrt(dot(displacement, displacement));
    std::string error;
    if (!simulation_engine.add_bond(
            simulation::Bond{first, second, equilibrium_length, 10.0}, error))
    {
        const std::wstring message(error.begin(), error.end());
        MessageBoxW(window, message.c_str(), L"Unable to create bond",
            MB_OK | MB_ICONERROR);
    }
    pending_bond_molecule_id = 0;
    invalidate_simulation_ui(window, false);
}

void update_camera_motion(HWND window)
{
    const ULONGLONG now = GetTickCount64();
    if (camera_state.last_motion_tick == 0)
    {
        camera_state.last_motion_tick = now;
        return;
    }

    const double elapsed = (std::min)(0.05,
        static_cast<double>(now - camera_state.last_motion_tick) / 1000.0);
    camera_state.last_motion_tick = now;

    const int forward = static_cast<int>(is_key_down('W') || is_key_down(VK_UP)) -
        static_cast<int>(is_key_down('S') || is_key_down(VK_DOWN));
    const int sideways = static_cast<int>(is_key_down('D') || is_key_down(VK_RIGHT)) -
        static_cast<int>(is_key_down('A') || is_key_down(VK_LEFT));
    const int vertical = simulation_engine.config().two_dimensional
        ? 0
        : static_cast<int>(is_key_down('E')) -
            static_cast<int>(is_key_down('Q'));
    const double diagonal_scale = forward != 0 && sideways != 0
        ? 0.7071067811865476
        : 1.0;
    const Vec3 forward_direction{
        -std::cos(camera_state.yaw), -std::sin(camera_state.yaw), 0.0};
    const Vec3 right_direction{
        -std::sin(camera_state.yaw), std::cos(camera_state.yaw), 0.0};
    const Vec3 desired_velocity =
        (forward_direction * (forward * diagonal_scale) +
            right_direction * (sideways * diagonal_scale) +
            Vec3{0.0, 0.0, static_cast<double>(vertical)}) * camera_move_speed;
    const double easing = 1.0 - std::exp(-elapsed / camera_ease_seconds);

    camera_state.velocity = camera_state.velocity +
        (desired_velocity - camera_state.velocity) * easing;
    camera_state.target = camera_state.target + camera_state.velocity * elapsed;
    if (simulation_engine.config().two_dimensional)
    {
        camera_state.target.z = 0.0;
    }

    RECT client_area{};
    GetClientRect(window, &client_area);
    const RECT area = scene_area(client_area);
    InvalidateRect(window, &area, FALSE);
    if (forward == 0 && sideways == 0 && vertical == 0 &&
        std::sqrt(dot(camera_state.velocity, camera_state.velocity)) <
            camera_stop_threshold)
    {
        stop_camera_motion(window);
    }
}

void reset_view(HWND window)
{
    camera_state = CameraState{};
    camera_state.yaw = -pi / 4.0;
    camera_state.pitch = pi / 3.0;
    camera_state.distance = camera_default_distance;
    stop_camera_motion(window);
}

void toggle_dimension_mode(HWND window)
{
    const bool enabling_2d =
        !simulation_engine.config().two_dimensional;
    if (enabling_2d)
    {
        saved_3d_yaw = camera_state.yaw;
        saved_3d_pitch = camera_state.pitch;
        saved_3d_camera = true;
    }
    if (!simulation_engine.set_dimension_mode(enabling_2d))
    {
        MessageBoxW(window, L"Не удалось изменить размерность симуляции.",
            L"Размерность", MB_OK | MB_ICONERROR);
        return;
    }
    stop_camera_motion(window);
    wall_tool_active = false;
    wall_dragging = false;
    if (enabling_2d)
    {
        camera_state.target.z = 0.0;
        camera_state.yaw = -pi / 2.0;
        camera_state.pitch = 1.52;
        molecule_placement_height = 0.0;
    }
    else
    {
        camera_state.yaw = saved_3d_camera ? saved_3d_yaw : -pi / 4.0;
        camera_state.pitch = saved_3d_camera ? saved_3d_pitch : pi / 3.0;
        molecule_placement_height =
            element_display_radius(selected_element_number);
    }
    invalidate_simulation_ui(window, true);
}

void place_molecule(HWND window, POINT position)
{
    if (!ram_budget_allows_molecule(window))
    {
        return;
    }
    RECT client_area{};
    GetClientRect(window, &client_area);
    Vec3 world_position{};
    const double placement_z = simulation_engine.config().two_dimensional
        ? 0.0 : molecule_placement_height;
    if (!screen_to_plane(client_area, position, placement_z, world_position))
    {
        return;
    }
    const elements::Element* element =
        elements::find(selected_element_number);
    if (element == nullptr)
    {
        MessageBoxW(window, L"Выбранный элемент недоступен.",
            L"Создание атома", MB_OK | MB_ICONERROR);
        return;
    }
    const double sigma = element_model_sigma(*element);
    constexpr double contact_scale = 1.122462048309373;
    for (const simulation::Particle& particle :
        simulation_engine.particles())
    {
        const double dx = world_position.x - particle.position.x;
        const double dy = world_position.y - particle.position.y;
        const double dz = simulation_engine.config().two_dimensional
            ? 0.0 : world_position.z - particle.position.z;
        const double minimum_distance =
            0.5 * (sigma + particle.sigma) * contact_scale;
        if (dx * dx + dy * dy + dz * dz <
            minimum_distance * minimum_distance)
        {
            MessageBoxW(window,
                L"В этом месте атом пересечётся с уже существующей частицей. "
                L"Выберите свободное место.",
                L"Частицы пересекаются", MB_OK | MB_ICONINFORMATION);
            return;
        }
    }
    if (!record_undo_state(window))
    {
        return;
    }
    const std::size_t particle_index =
        simulation_engine.add_particle(world_position);
    if (!configure_particle_element(
            particle_index, selected_element_number))
    {
        MessageBoxW(window, L"Unable to initialize molecule physics properties.",
            L"Simulation error", MB_OK | MB_ICONERROR);
        return;
    }
    selected_molecule_id =
        static_cast<std::uint64_t>(particle_index + 1);
    selected_particles.clear();
}

bool begin_molecule_interaction(
    HWND window, const RECT& client_area, POINT screen)
{
    molecule_dragging = false;
    interacting_particle = static_cast<std::size_t>(-1);
    const std::uint64_t molecule_id = pick_molecule(client_area, screen);
    if (molecule_id == 0)
    {
        selected_molecule_id = 0;
        selected_particles.clear();
        return false;
    }

    selected_molecule_id = molecule_id;
    selected_particles.clear();
    if (interaction_tool == InteractionTool::select ||
        !simulation_running)
    {
        return true;
    }
    Vec3 cursor_position{};
    const Vec3 molecule_position = simulation_engine.particles()[
        static_cast<std::size_t>(molecule_id - 1)].position;
    if (screen_to_plane(client_area, screen, molecule_position.z, cursor_position))
    {
        interacting_particle =
            static_cast<std::size_t>(molecule_id - 1);
        if (interacting_particle >= simulation_engine.particles().size())
        {
            interacting_particle = static_cast<std::size_t>(-1);
            MessageBoxW(window,
                L"The selected molecule has no simulation particle.",
                L"Simulation error", MB_OK | MB_ICONERROR);
            return true;
        }
        if (!record_undo_state(window))
        {
            interacting_particle = static_cast<std::size_t>(-1);
            return true;
        }
        molecule_drag_offset = molecule_position - cursor_position;
        force_drag_start_position = screen;
        pointer_position = screen;
        molecule_dragging = true;
        if (!update_interaction_force(window, true))
        {
            set_simulation_running(window, false);
        }
    }
    return true;
}

void draw_preview_cursor(HWND window, POINT position)
{
    SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32515)));
    (void)window;
    (void)position;
}

void record_rendered_frame(LARGE_INTEGER started_at)
{
    LARGE_INTEGER finished_at{};
    QueryPerformanceCounter(&finished_at);
    const double render_time_ms = performance_frequency.QuadPart == 0
        ? 0.0
        : static_cast<double>(finished_at.QuadPart - started_at.QuadPart) *
            1000.0 / static_cast<double>(performance_frequency.QuadPart);
    if (!telemetry.has_frame_sample)
    {
        telemetry.frame_time_ms = render_time_ms;
        telemetry.has_frame_sample = true;
    }
    else
    {
        telemetry.frame_time_ms += (render_time_ms - telemetry.frame_time_ms) * 0.15;
    }

    ++telemetry.frames_since_sample;
    const ULONGLONG now = GetTickCount64();
    if (telemetry.frame_sample_started_at == 0)
    {
        telemetry.frame_sample_started_at = now;
    }
    const ULONGLONG elapsed = now - telemetry.frame_sample_started_at;
    if (elapsed >= 500)
    {
        telemetry.frames_per_second =
            static_cast<double>(telemetry.frames_since_sample) * 1000.0 /
            static_cast<double>(elapsed);
        telemetry.frames_since_sample = 0;
        telemetry.frame_sample_started_at = now;
    }
}

LRESULT CALLBACK window_procedure(HWND window, UINT message, WPARAM w_param, LPARAM l_param)
{
    if (message == WM_ERASEBKGND)
    {
        return 1;
    }

    if (message == WM_CREATE)
    {
        BOOL dark_title_bar = TRUE;
        if (FAILED(DwmSetWindowAttribute(window, 20, &dark_title_bar,
                sizeof(dark_title_bar))))
        {
            DwmSetWindowAttribute(window, 19, &dark_title_bar,
                sizeof(dark_title_bar));
        }
        const COLORREF caption_color = RGB(7, 7, 8);
        const COLORREF caption_text_color = RGB(240, 235, 227);
        DwmSetWindowAttribute(window, 35, &caption_color,
            sizeof(caption_color));
        DwmSetWindowAttribute(window, 36, &caption_text_color,
            sizeof(caption_text_color));

        window_device_context = GetDC(window);
        if (window_device_context == nullptr)
        {
            return -1;
        }

        PIXELFORMATDESCRIPTOR format{};
        format.nSize = sizeof(format);
        format.nVersion = 1;
        format.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL |
            PFD_SUPPORT_GDI | PFD_DOUBLEBUFFER;
        format.iPixelType = PFD_TYPE_RGBA;
        format.cColorBits = 32;
        format.cDepthBits = 24;
        format.iLayerType = PFD_MAIN_PLANE;
        const int pixel_format = ChoosePixelFormat(window_device_context, &format);
        if (pixel_format == 0 ||
            !SetPixelFormat(window_device_context, pixel_format, &format))
        {
            ReleaseDC(window, window_device_context);
            window_device_context = nullptr;
            return -1;
        }

        open_gl_context = wglCreateContext(window_device_context);
        if (open_gl_context == nullptr ||
            !wglMakeCurrent(window_device_context, open_gl_context))
        {
            if (open_gl_context != nullptr)
            {
                wglDeleteContext(open_gl_context);
                open_gl_context = nullptr;
            }
            ReleaseDC(window, window_device_context);
            window_device_context = nullptr;
            return -1;
        }

        glShadeModel(GL_SMOOTH);
        glClearDepth(1.0);
        glHint(GL_PERSPECTIVE_CORRECTION_HINT, GL_NICEST);
        const auto* vendor = reinterpret_cast<const char*>(
            glGetString(GL_VENDOR));
        const auto* renderer = reinterpret_cast<const char*>(
            glGetString(GL_RENDERER));
        const auto* version = reinterpret_cast<const char*>(
            glGetString(GL_VERSION));
        if (vendor != nullptr && renderer != nullptr && version != nullptr)
        {
            graphics_renderer = std::string(vendor) + " | " + renderer +
                " | OpenGL " + version;
        }
        wglMakeCurrent(nullptr, nullptr);
        if (!create_overlay_fonts())
        {
            destroy_overlay_fonts();
            wglDeleteContext(open_gl_context);
            open_gl_context = nullptr;
            ReleaseDC(window, window_device_context);
            window_device_context = nullptr;
            return -1;
        }
        return 0;
    }

    if (message == WM_SIZE)
    {
        if (w_param != SIZE_MINIMIZED)
        {
            resize_detached_interface_window(window);
            InvalidateRect(window, nullptr, FALSE);
        }
        return 0;
    }

    if (message == WM_DISPLAYCHANGE)
    {
        if (fullscreen)
        {
            const HMONITOR monitor =
                MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
            MONITORINFO monitor_info{};
            monitor_info.cbSize = sizeof(monitor_info);
            if (!GetMonitorInfoW(monitor, &monitor_info) ||
                !SetWindowPos(window, HWND_TOP,
                    monitor_info.rcMonitor.left, monitor_info.rcMonitor.top,
                    monitor_info.rcMonitor.right - monitor_info.rcMonitor.left,
                    monitor_info.rcMonitor.bottom - monitor_info.rcMonitor.top,
                    SWP_FRAMECHANGED | SWP_NOOWNERZORDER))
            {
                MessageBoxW(window,
                    L"Unable to resize the fullscreen window for the display.",
                    L"Bonderium", MB_OK | MB_ICONERROR);
            }
        }
        InvalidateRect(window, nullptr, FALSE);
        return 0;
    }

    if (message == WM_DPICHANGED)
    {
        if (!fullscreen)
        {
            const auto* suggested =
                reinterpret_cast<const RECT*>(l_param);
            if (!SetWindowPos(window, nullptr,
                    suggested->left, suggested->top,
                    suggested->right - suggested->left,
                    suggested->bottom - suggested->top,
                    SWP_NOZORDER | SWP_NOACTIVATE))
            {
                MessageBoxW(window, L"Unable to apply the display scaling.",
                    L"Bonderium", MB_OK | MB_ICONERROR);
            }
        }
        destroy_overlay_fonts();
        if (!create_overlay_fonts(static_cast<int>(HIWORD(w_param))))
        {
            destroy_overlay_fonts();
            MessageBoxW(window, L"Unable to recreate the interface fonts.",
                L"Bonderium", MB_OK | MB_ICONERROR);
            PostMessageW(window, WM_CLOSE, 0, 0);
            return 0;
        }
        InvalidateRect(window, nullptr, FALSE);
        return 0;
    }

    if (message == WM_PAINT)
    {
        LARGE_INTEGER render_started_at{};
        QueryPerformanceCounter(&render_started_at);
        PAINTSTRUCT paint{};
        HDC paint_context = BeginPaint(window, &paint);
        RECT client_area{};
        GetClientRect(window, &client_area);
        const RECT area = scene_area(client_area);
        const bool scene_needs_render =
            paint.rcPaint.left < area.right &&
            paint.rcPaint.right > area.left &&
            paint.rcPaint.top < area.bottom &&
            paint.rcPaint.bottom > area.top;

        const bool scene_rendered = scene_needs_render &&
            window_device_context != nullptr && open_gl_context != nullptr &&
            wglMakeCurrent(window_device_context, open_gl_context);
        if (scene_rendered)
        {
            render_scene(client_area);
            if (!SwapBuffers(window_device_context))
            {
                wglMakeCurrent(nullptr, nullptr);
                EndPaint(window, &paint);
                MessageBoxW(window,
                    L"Unable to present the 3D scene. Try Performance mode in OPT.",
                    L"Bonderium — graphics error",
                    MB_OK | MB_ICONERROR);
                return 0;
            }
            wglMakeCurrent(nullptr, nullptr);
        }
        if (scene_rendered)
        {
            draw_overlay(paint_context, client_area, paint.rcPaint);
        }
        else if (!separate_interface_windows)
        {
            if (window_device_context == nullptr || open_gl_context == nullptr)
            {
                fill_rectangle(paint_context, client_area, canvas_color);
                const wchar_t* error =
                    L"Unable to initialize the 3D graphics context.";
                TextOutW(paint_context, 24, 24, error,
                    static_cast<int>(std::wcslen(error)));
            }
            if (toolbar_visible &&
                rectangles_intersect(paint.rcPaint, toolbar_area(client_area)))
            {
                draw_toolbar_overlay(paint_context, client_area);
            }
            if (footer_visible &&
                rectangles_intersect(paint.rcPaint, footer_area(client_area)))
            {
                draw_footer_overlay(paint_context, client_area);
            }
            if (rectangles_intersect(
                    paint.rcPaint, status_bar_area(client_area)))
            {
                draw_status_bar_overlay(paint_context, client_area);
            }
            if (tools_panel_visible &&
                rectangles_intersect(
                    paint.rcPaint, tools_panel_area(client_area)))
            {
                draw_tools_panel_overlay(paint_context, client_area);
            }
            if (rectangles_intersect(paint.rcPaint,
                    RECT{client_area.left,
                        client_area.top + (toolbar_visible
                            ? toolbar_height : 0),
                        client_area.left + workspace_rail_width,
                        client_area.bottom}))
            {
                draw_workspace_rail(paint_context, client_area);
            }
        }
        draw_empty_scene_guidance(paint_context, client_area);
        if (button_help_visible && button_help_window == window)
        {
            draw_button_help(paint_context, client_area);
        }
        EndPaint(window, &paint);
        if (scene_rendered)
        {
            record_rendered_frame(render_started_at);
        }
        return 0;
    }

    if (message == WM_KEYDOWN)
    {
        if (w_param == 'Z' &&
            (GetKeyState(VK_CONTROL) & 0x8000) != 0 &&
            (l_param & (1L << 30)) == 0)
        {
            undo_last_action(window);
            return 0;
        }
        if (w_param == VK_F11 && (l_param & (1L << 30)) == 0)
        {
            if (!separate_interface_windows)
            {
                toggle_fullscreen(window);
            }
            return 0;
        }
        if (w_param == VK_F2 && (l_param & (1L << 30)) == 0)
        {
            show_panels_menu(window);
            return 0;
        }
        if (w_param == VK_F1 && (l_param & (1L << 30)) == 0)
        {
            show_help(window);
            return 0;
        }
        if (w_param == VK_ESCAPE && (molecule_tool_active || bond_tool_active ||
                molecular_tool != MolecularTool::select ||
                square_lattice_dragging || lasso_dragging || wall_tool_active ||
                wall_dragging))
        {
            if (square_lattice_dragging)
            {
                square_lattice_dragging = false;
                square_lattice_for_scenario = false;
                ReleaseCapture();
            }
            if (wall_dragging)
            {
                wall_dragging = false;
                ReleaseCapture();
            }
            if (lasso_dragging)
            {
                lasso_dragging = false;
                lasso_points.clear();
                ReleaseCapture();
            }
            wall_tool_active = false;
            molecular_tool = MolecularTool::select;
            set_molecule_tool(window, false);
            return 0;
        }
        if (w_param == '2' && (l_param & (1L << 30)) == 0)
        {
            if (!simulation_engine.config().two_dimensional)
            {
                toggle_dimension_mode(window);
            }
            return 0;
        }
        if (w_param == '3' && (l_param & (1L << 30)) == 0)
        {
            if (simulation_engine.config().two_dimensional)
            {
                toggle_dimension_mode(window);
            }
            return 0;
        }
        if (w_param == 'C' && (l_param & (1L << 30)) == 0)
        {
            set_molecule_tool(window, !molecule_tool_active);
            return 0;
        }
        if (w_param == VK_SPACE && (l_param & (1L << 30)) == 0)
        {
            set_simulation_running(window, !simulation_running);
            return 0;
        }
        if (w_param == 'B' && (l_param & (1L << 30)) == 0)
        {
            set_bond_tool(window, !bond_tool_active);
            return 0;
        }
        if (w_param == VK_OEM_4 && (l_param & (1L << 30)) == 0)
        {
            if ((GetKeyState(VK_SHIFT) & 0x8000) != 0)
            {
                adjust_target_temperature(window, -0.05);
            }
            else
            {
                adjust_selected_charge(window, -0.5);
            }
            return 0;
        }
        if (w_param == VK_OEM_6 && (l_param & (1L << 30)) == 0)
        {
            if ((GetKeyState(VK_SHIFT) & 0x8000) != 0)
            {
                adjust_target_temperature(window, 0.05);
            }
            else
            {
                adjust_selected_charge(window, 0.5);
            }
            return 0;
        }
        if ((l_param & (1L << 30)) == 0)
        {
            auto& config = simulation_engine.config();
            bool controls_changed = true;
            switch (w_param)
            {
            case 'T':
                switch (config.thermostat)
                {
                case simulation::Thermostat::none:
                    config.thermostat = simulation::Thermostat::andersen;
                    break;
                case simulation::Thermostat::andersen:
                    config.thermostat = simulation::Thermostat::berendsen;
                    break;
                case simulation::Thermostat::berendsen:
                    config.thermostat =
                        simulation::Thermostat::acceleration_damping;
                    break;
                case simulation::Thermostat::acceleration_damping:
                    config.thermostat = simulation::Thermostat::none;
                    break;
                }
                break;
            case 'I':
                config.integrator =
                    config.integrator == simulation::Integrator::velocity_verlet
                    ? simulation::Integrator::kick_drift_kick
                    : simulation::Integrator::velocity_verlet;
                break;
            case 'O':
                config.coulomb_solver =
                    config.coulomb_solver == simulation::CoulombSolver::direct
                    ? simulation::CoulombSolver::barnes_hut
                    : simulation::CoulombSolver::direct;
                break;
            case 'P':
                switch (config.boundary_mode)
                {
                case simulation::BoundaryMode::none:
                    config.boundary_mode = simulation::BoundaryMode::soft;
                    break;
                case simulation::BoundaryMode::soft:
                    config.boundary_mode =
                        simulation::BoundaryMode::reflective;
                    break;
                case simulation::BoundaryMode::reflective:
                    config.boundary_mode =
                        simulation::BoundaryMode::periodic;
                    break;
                case simulation::BoundaryMode::periodic:
                    config.boundary_mode = simulation::BoundaryMode::none;
                    break;
                }
                break;
            case 'G':
                config.gravity_z = config.gravity_z == 0.0 ? -1.0 : 0.0;
                break;
            default:
                controls_changed = false;
                break;
            }
            if (controls_changed)
            {
                simulation_engine.invalidate_forces();
                invalidate_simulation_ui(window, true);
                return 0;
            }
        }

        switch (w_param)
        {
        case 'W':
        case 'A':
        case 'S':
        case 'D':
        case 'Q':
        case 'E':
        case VK_LEFT:
        case VK_RIGHT:
        case VK_UP:
        case VK_DOWN:
            start_camera_motion(window);
            break;
        case VK_HOME:
            reset_view(window);
            break;
        default:
            return DefWindowProcW(window, message, w_param, l_param);
        }
        RECT client_area{};
        GetClientRect(window, &client_area);
        const RECT area = scene_area(client_area);
        InvalidateRect(window, &area, FALSE);
        return 0;
    }

    if (message == WM_MOUSEMOVE)
    {
        const POINT position{
            static_cast<short>(LOWORD(l_param)),
            static_cast<short>(HIWORD(l_param))};
        TRACKMOUSEEVENT tracking{};
        tracking.cbSize = sizeof(tracking);
        tracking.dwFlags = TME_LEAVE;
        tracking.hwndTrack = window;
        TrackMouseEvent(&tracking);
        if (time_slider_dragging)
        {
            set_time_flow_from_pointer(window, position);
            return 0;
        }
        RECT client_area{};
        GetClientRect(window, &client_area);
        const RECT area = scene_area(client_area);
        const bool over_scene = PtInRect(&area, position) != FALSE;
        update_button_hover(window, client_area, position);
        const bool scene_changed = position.x != pointer_position.x ||
            position.y != pointer_position.y || over_scene != pointer_over_scene;
        pointer_position = position;
        pointer_over_scene = over_scene;
        if (molecule_dragging &&
            !update_interaction_force(window, true))
        {
            set_simulation_running(window, false);
            return 0;
        }
        if (orbit_dragging)
        {
            camera_state.yaw -= (position.x - drag_last_position.x) * 0.008;
            camera_state.pitch = (std::clamp)(
                camera_state.pitch + (position.y - drag_last_position.y) * 0.008,
                -0.08, 1.50);
            drag_last_position = position;
            InvalidateRect(window, &area, FALSE);
        }
        else if (pan_dragging)
        {
            const double scale = camera_state.distance * 0.003;
            if (simulation_engine.config().two_dimensional)
            {
                camera_state.target.x -=
                    (position.x - drag_last_position.x) * scale;
                camera_state.target.y +=
                    (position.y - drag_last_position.y) * scale;
            }
            else
            {
                camera_state.target.x -=
                    (position.x - drag_last_position.x) *
                    std::cos(camera_state.yaw) * scale;
                camera_state.target.y -=
                    (position.x - drag_last_position.x) *
                    std::sin(camera_state.yaw) * scale;
                camera_state.target.z +=
                    (position.y - drag_last_position.y) * scale;
            }
            drag_last_position = position;
            InvalidateRect(window, &area, FALSE);
        }
        else if (molecule_dragging)
        {
            InvalidateRect(window, &area, FALSE);
        }
        else if (lasso_dragging)
        {
            if (lasso_points.empty() ||
                std::abs(position.x - lasso_points.back().x) +
                    std::abs(position.y - lasso_points.back().y) >= 3)
            {
                if (lasso_points.size() < 10000)
                {
                    lasso_points.push_back(position);
                }
            }
            InvalidateRect(window, &area, FALSE);
        }
        else if (square_lattice_dragging)
        {
            Vec3 world_position{};
            if (screen_to_plane(client_area, position,
                    square_lattice_start.z, world_position))
            {
                square_lattice_end = world_position;
            }
            InvalidateRect(window, &area, FALSE);
        }
        else if (wall_dragging)
        {
            Vec3 world_position{};
            if (screen_to_plane(client_area, position, wall_start.z,
                    world_position))
            {
                wall_end = Vec3{
                    std::round(world_position.x),
                    std::round(world_position.y),
                    wall_start.z};
            }
            InvalidateRect(window, &area, FALSE);
        }

        if (molecule_tool_active && over_scene)
        {
            draw_preview_cursor(window, position);
        }
        if (scene_changed && molecule_tool_active)
        {
            InvalidateRect(window, &area, FALSE);
        }
        return 0;
    }

    if (message == WM_MOUSELEAVE)
    {
        pointer_over_scene = false;
        if (!separate_interface_windows)
        {
            workspace_pointer_position = POINT{-1, -1};
        }
        RECT client_area{};
        GetClientRect(window, &client_area);
        update_button_hover(window, client_area, POINT{-1, -1});
        const RECT toolbar = toolbar_area(client_area);
        const RECT rail{client_area.left,
            client_area.top + (toolbar_visible ? toolbar_height : 0),
            client_area.left + workspace_rail_width,
            client_area.bottom};
        InvalidateRect(window, &toolbar, FALSE);
        InvalidateRect(window, &rail, FALSE);
        if (molecule_tool_active)
        {
            SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)));
            const RECT area = scene_area(client_area);
            InvalidateRect(window, &area, FALSE);
        }
        return 0;
    }

    if (message == WM_RBUTTONDOWN && pointer_over_scene &&
        !simulation_engine.config().two_dimensional)
    {
        orbit_dragging = true;
        drag_last_position = POINT{
            static_cast<short>(LOWORD(l_param)),
            static_cast<short>(HIWORD(l_param))};
        SetCapture(window);
        return 0;
    }

    if (message == WM_LBUTTONUP && molecule_dragging)
    {
        stop_molecule_interaction(window);
        ReleaseCapture();
        return 0;
    }

    if (message == WM_LBUTTONUP && lasso_dragging)
    {
        RECT client_area{};
        GetClientRect(window, &client_area);
        const POINT position{
            static_cast<short>(LOWORD(l_param)),
            static_cast<short>(HIWORD(l_param))};
        if (lasso_points.empty() ||
            std::abs(position.x - lasso_points.back().x) +
                std::abs(position.y - lasso_points.back().y) >= 3)
        {
            if (lasso_points.size() < 10000)
            {
                lasso_points.push_back(position);
            }
        }
        lasso_dragging = false;
        finish_lasso_selection(window, client_area);
        ReleaseCapture();
        return 0;
    }

    if (message == WM_LBUTTONUP && time_slider_dragging)
    {
        time_slider_dragging = false;
        ReleaseCapture();
        return 0;
    }

    if (message == WM_LBUTTONUP && square_lattice_dragging)
    {
        const bool scenario_lattice = square_lattice_for_scenario;
        square_lattice_dragging = false;
        ReleaseCapture();
        bool placed = false;
        if (scenario_lattice)
        {
            const double side = (std::max)(
                std::abs(square_lattice_end.x - square_lattice_start.x),
                std::abs(square_lattice_end.y - square_lattice_start.y));
            if (side >= 0.1)
            {
                ScenarioStep step;
                step.action = ScenarioAction::spawn_lattice;
                step.duration_seconds = pending_lattice_duration;
                step.lattice_count = square_lattice_count;
                step.lattice_start = square_lattice_start;
                step.lattice_end = square_lattice_end;
                scenario_steps.push_back(std::move(step));
                placed = true;
            }
            else
            {
                MessageBoxW(window,
                    L"Нарисуйте квадрат размером не менее 0.1 единицы.",
                    L"Шаг сценария", MB_OK | MB_ICONINFORMATION);
            }
            square_lattice_for_scenario = false;
        }
        else
        {
            placed = place_square_lattice(window);
        }
        molecular_tool = MolecularTool::select;
        if (placed)
        {
            invalidate_simulation_ui(window, true);
        }
        else
        {
            RECT client_area{};
            GetClientRect(window, &client_area);
            const RECT area = scene_area(client_area);
            InvalidateRect(window, &area, FALSE);
        }
        return 0;
    }

    if (message == WM_LBUTTONUP && wall_dragging)
    {
        wall_dragging = false;
        ReleaseCapture();
        simulation::Wall wall{
            wall_start, wall_end,
            !simulation_engine.config().two_dimensional};
        std::string error;
        if (!simulation_engine.add_wall(wall, error))
        {
            const std::wstring message_text(error.begin(), error.end());
            MessageBoxW(window, message_text.c_str(),
                L"Не удалось создать стену", MB_OK | MB_ICONWARNING);
        }
        else
        {
            invalidate_simulation_ui(window, true);
        }
        return 0;
    }

    if (message == WM_RBUTTONUP && orbit_dragging)
    {
        orbit_dragging = false;
        ReleaseCapture();
        return 0;
    }

    if (message == WM_MBUTTONDOWN)
    {
        const POINT position{
            static_cast<short>(LOWORD(l_param)),
            static_cast<short>(HIWORD(l_param))};
        RECT client_area{};
        GetClientRect(window, &client_area);
        update_button_hover(window, client_area, position);
        if (pointer_over_scene)
        {
            pan_dragging = true;
            drag_last_position = position;
            SetCapture(window);
        }
        return 0;
    }

    if (message == WM_MBUTTONUP && pan_dragging)
    {
        pan_dragging = false;
        ReleaseCapture();
        return 0;
    }

    if (message == WM_CAPTURECHANGED)
    {
        orbit_dragging = false;
        pan_dragging = false;
        time_slider_dragging = false;
        const bool cancelled_lattice = square_lattice_dragging;
        const bool cancelled_wall = wall_dragging;
        const bool cancelled_lasso = lasso_dragging;
        square_lattice_dragging = false;
        wall_dragging = false;
        lasso_dragging = false;
        if (cancelled_lasso)
        {
            lasso_points.clear();
            RECT client_area{};
            GetClientRect(window, &client_area);
            const RECT area = scene_area(client_area);
            InvalidateRect(window, &area, FALSE);
        }
        if (cancelled_lattice)
        {
            square_lattice_for_scenario = false;
            molecular_tool = MolecularTool::select;
        }
        if (cancelled_wall)
        {
            wall_tool_active = false;
        }
        if (molecule_dragging)
        {
            stop_molecule_interaction(window);
        }
    }

    if (message == WM_LBUTTONDOWN)
    {
        dismiss_button_help(window);
        const POINT position{
            static_cast<short>(LOWORD(l_param)),
            static_cast<short>(HIWORD(l_param))};
        RECT client_area{};
        GetClientRect(window, &client_area);
        if (simulation_engine.particles().empty() && !tools_panel_visible)
        {
            const RECT empty_scene_action =
                empty_scene_action_area(client_area);
            if (PtInRect(&empty_scene_action, position))
            {
                workspace_page = WorkspacePage::objects;
                tools_panel_visible = true;
                InvalidateRect(window, nullptr, FALSE);
                return 0;
            }
        }
        if (!separate_interface_windows)
        {
            const WorkspacePage pages[]{
                WorkspacePage::objects,
                WorkspacePage::dynamics,
                WorkspacePage::experiments,
                WorkspacePage::thermodynamics,
                WorkspacePage::model_info,
                WorkspacePage::settings};
            for (const WorkspacePage page : pages)
            {
                const RECT category =
                    workspace_category_area(client_area, page);
                if (PtInRect(&category, position))
                {
                    start_button_ripple(window, category, position);
                    if (page == WorkspacePage::calculator)
                    {
                        show_calculator_window(window);
                        return 0;
                    }
                    workspace_page = workspace_page == page
                        ? WorkspacePage::closed : page;
                    tools_panel_visible =
                        workspace_page != WorkspacePage::closed;
                    wall_tool_active = false;
                    InvalidateRect(window, nullptr, FALSE);
                    return 0;
                }
            }
        }
        const RECT time_slider = time_flow_slider_area(client_area);
        if (toolbar_visible && PtInRect(&time_slider, position))
        {
            time_slider_dragging = true;
            SetCapture(window);
            set_time_flow_from_pointer(window, position);
            return 0;
        }
        const RECT button_area = molecule_tool_area(client_area);
        const RECT simulation_button = simulation_tool_area(client_area);
        const RECT save_button = save_project_tool_area(client_area);
        const RECT graphics_button = graphics_tool_area(client_area);
        const RECT tools_panel = tools_panel_area(client_area);
        const RECT tools_close{
            tools_panel.right - 34, tools_panel.top,
            tools_panel.right - 4, tools_panel.top + 38};
        if (tools_panel_visible &&
            PtInRect(&tools_close, position))
        {
            tools_panel_visible = false;
            workspace_page = WorkspacePage::closed;
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        }
        if (tools_panel_visible)
        {
            const int row_count =
                workspace_page == WorkspacePage::objects ? 17 :
                workspace_page == WorkspacePage::settings ? 12 :
                workspace_page == WorkspacePage::dynamics ? 7 :
                    workspace_page == WorkspacePage::experiments ? 11 :
                    workspace_page == WorkspacePage::thermodynamics ? 2 : 0;
            for (int row = 0; row < row_count; ++row)
            {
                const RECT tool_button =
                    tools_panel_button_area(client_area, row);
                if (!PtInRect(&tool_button, position))
                {
                    continue;
                }
                start_button_ripple(window, tool_button, position);
                if (workspace_page == WorkspacePage::settings)
                {
                    if (row < 5)
                    {
                        apply_visual_style(
                            static_cast<VisualStyle>(row));
                        InvalidateRect(window, nullptr, FALSE);
                    }
                    else if (row == 5)
                    {
                        graphics_quality =
                            graphics_quality == GraphicsQuality::performance
                            ? GraphicsQuality::balanced
                            : graphics_quality == GraphicsQuality::balanced
                            ? GraphicsQuality::quality
                            : GraphicsQuality::performance;
                        InvalidateRect(window, nullptr, FALSE);
                    }
                    else if (row == 6)
                    {
                        grid_visible = !grid_visible;
                        InvalidateRect(window, nullptr, FALSE);
                    }
                    else if (row == 7)
                    {
                        show_chart_window(window);
                    }
                    else if (row == 8)
                    {
                        show_graphics_menu(window, true);
                    }
                    else if (row == 9)
                    {
                        configure_graphics_for_this_pc(window);
                    }
                    else if (row == 10)
                    {
                        restart_application(window);
                    }
                    else if (row == 11)
                    {
                        english_language = !english_language;
                        save_user_settings(window);
                        refresh_calculator_language();
                        InvalidateRect(window, nullptr, FALSE);
                        if (detached_interface_window != nullptr)
                        {
                            InvalidateRect(
                                detached_interface_window, nullptr, FALSE);
                        }
                    }
                    return 0;
                }
                if (workspace_page == WorkspacePage::thermodynamics)
                {
                    if (row == 0)
                    {
                        show_chart_window(window);
                    }
                    else
                    {
                        show_calculator_window(window);
                    }
                    return 0;
                }
                if (workspace_page == WorkspacePage::dynamics)
                {
                    auto& config = simulation_engine.config();
                    switch (row)
                    {
                    case 0:
                        show_interaction_menu(window);
                        break;
                    case 1:
                        config.thermostat =
                            config.thermostat == simulation::Thermostat::none
                            ? simulation::Thermostat::andersen
                            : config.thermostat == simulation::Thermostat::andersen
                            ? simulation::Thermostat::berendsen
                            : config.thermostat ==
                                simulation::Thermostat::berendsen
                            ? simulation::Thermostat::acceleration_damping
                            : simulation::Thermostat::none;
                        simulation_engine.invalidate_forces();
                        invalidate_simulation_ui(window, true);
                        break;
                    case 2:
                        config.integrator =
                            config.integrator ==
                                simulation::Integrator::velocity_verlet
                            ? simulation::Integrator::kick_drift_kick
                            : simulation::Integrator::velocity_verlet;
                        simulation_engine.invalidate_forces();
                        invalidate_simulation_ui(window, true);
                        break;
                    case 3:
                        config.coulomb_solver =
                            config.coulomb_solver ==
                                simulation::CoulombSolver::barnes_hut
                            ? simulation::CoulombSolver::direct
                            : simulation::CoulombSolver::barnes_hut;
                        simulation_engine.invalidate_forces();
                        invalidate_simulation_ui(window, true);
                        break;
                    case 4:
                        config.boundary_mode =
                            config.boundary_mode ==
                                simulation::BoundaryMode::none
                            ? simulation::BoundaryMode::reflective
                            : simulation::BoundaryMode::none;
                        simulation_engine.invalidate_forces();
                        invalidate_simulation_ui(window, true);
                        break;
                    case 5:
                        config.gravity_z =
                            config.gravity_z == 0.0 ? -1.0 : 0.0;
                        simulation_engine.invalidate_forces();
                        invalidate_simulation_ui(window, true);
                        break;
                    case 6:
                        show_chart_window(window);
                        break;
                    default:
                        break;
                    }
                    return 0;
                }
                if (workspace_page == WorkspacePage::experiments)
                {
                    switch (row)
                    {
                    case 0:
                        show_periodic_table(window);
                        break;
                    case 1:
                        apply_selected_element_to_particles(window);
                        break;
                    case 2:
                        edit_selected_particle_parameters(window);
                        break;
                    case 3:
                        thermalize_experiment_particles(window);
                        break;
                    case 4:
                        reset_experiment_velocities(window);
                        break;
                    case 5:
                        invert_experiment_charges(window);
                        break;
                    case 6:
                        create_gas_sample(window);
                        break;
                    case 7:
                        create_ionic_pair_sample(window);
                        break;
                    case 8:
                        create_water_sample(window);
                        break;
                    case 9:
                        create_crystal_sample(window);
                        break;
                    case 10:
                        particle_trails.set_enabled(!particle_trails.enabled());
                        invalidate_simulation_ui(window, true);
                        break;
                    default:
                        break;
                    }
                    return 0;
                }
                if (workspace_page != WorkspacePage::objects)
                {
                    return 0;
                }
                switch (row)
                {
                case 0:
                    set_molecule_tool(window, !molecule_tool_active);
                    break;
                case 1:
                    set_bond_tool(window, !bond_tool_active);
                    break;
                case 2:
                    show_interaction_menu(window);
                    break;
                case 3:
                    toggle_selected_particles_fixed(window);
                    break;
                case 4:
                    if (molecular_tool != MolecularTool::multi_select &&
                        selected_particles.empty() &&
                        selected_molecule_id > 0 &&
                        selected_molecule_id <=
                            simulation_engine.particles().size())
                    {
                        selected_particles.push_back(
                            static_cast<std::size_t>(
                                selected_molecule_id - 1));
                    }
                    molecular_tool =
                        molecular_tool == MolecularTool::multi_select
                        ? MolecularTool::select
                        : MolecularTool::multi_select;
                    square_lattice_for_scenario = false;
                    molecule_tool_active = false;
                    bond_tool_active = false;
                    square_lattice_dragging = false;
                    invalidate_simulation_ui(window, true);
                    break;
                case 5:
                    configure_square_lattice(window);
                    break;
                case 6:
                    show_scenario_step_menu(window);
                    break;
                case 7:
                    toggle_scenario(window);
                    break;
                case 8:
                    clear_scenario(window);
                    break;
                case 9:
                    wall_tool_active = !wall_tool_active;
                    molecule_tool_active = false;
                    bond_tool_active = false;
                    molecular_tool = MolecularTool::select;
                    square_lattice_dragging = false;
                    square_lattice_for_scenario = false;
                    wall_dragging = false;
                    invalidate_simulation_ui(window, true);
                    break;
                case 10:
                    toggle_dimension_mode(window);
                    break;
                case 11:
                    show_periodic_table(window);
                    break;
                case 12:
                    molecular_tool =
                        molecular_tool == MolecularTool::lasso_select
                        ? MolecularTool::select
                        : MolecularTool::lasso_select;
                    molecule_tool_active = false;
                    bond_tool_active = false;
                    wall_tool_active = false;
                    square_lattice_dragging = false;
                    square_lattice_for_scenario = false;
                    lasso_dragging = false;
                    lasso_points.clear();
                    invalidate_simulation_ui(window, true);
                    break;
                case 13:
                    show_object_management_menu(window);
                    break;
                case 14:
                    add_constant_force_to_selection(window);
                    break;
                case 15:
                    clear_constant_force_from_selection(window);
                    break;
                case 16:
                    undo_last_action(window);
                    break;
                default:
                    break;
                }
                return 0;
            }
        }
        if (toolbar_visible && PtInRect(&graphics_button, position))
        {
            start_button_ripple(window, graphics_button, position);
            SetFocus(window);
            show_graphics_menu(window);
            return 0;
        }
        if (toolbar_visible && PtInRect(&save_button, position))
        {
            start_button_ripple(window, save_button, position);
            save_project_dialog(window);
            return 0;
        }
        if (toolbar_visible && PtInRect(&simulation_button, position))
        {
            start_button_ripple(window, simulation_button, position);
            SetFocus(window);
            set_simulation_running(window, !simulation_running);
            return 0;
        }
        if (toolbar_visible && PtInRect(&button_area, position))
        {
            start_button_ripple(window, button_area, position);
            SetFocus(window);
            set_molecule_tool(window, !molecule_tool_active);
            return 0;
        }
        const RECT area = scene_area(client_area);
        if (molecular_tool == MolecularTool::lasso_select &&
            PtInRect(&area, position))
        {
            lasso_points.clear();
            lasso_points.push_back(position);
            lasso_dragging = true;
            SetCapture(window);
            InvalidateRect(window, &area, FALSE);
            return 0;
        }
        if (bond_tool_active && PtInRect(&area, position))
        {
            select_bond_endpoint(window, position);
            return 0;
        }
        if (molecular_tool == MolecularTool::square_lattice &&
            PtInRect(&area, position))
        {
            Vec3 world_position{};
            const double placement_z =
                simulation_engine.config().two_dimensional
                ? 0.0 : molecule_placement_height;
            if (screen_to_plane(client_area, position,
                    placement_z, world_position))
            {
                square_lattice_start = world_position;
                square_lattice_end = world_position;
                square_lattice_dragging = true;
                SetCapture(window);
                InvalidateRect(window, &area, FALSE);
            }
            return 0;
        }
        if (wall_tool_active && PtInRect(&area, position))
        {
            const bool two_dimensional =
                simulation_engine.config().two_dimensional;
            const double wall_z = two_dimensional
                ? 0.0 : std::round(camera_state.target.z);
            Vec3 world_position{};
            if (screen_to_plane(client_area, position, wall_z,
                    world_position))
            {
                wall_start = Vec3{
                    std::round(world_position.x),
                    std::round(world_position.y), wall_z};
                wall_end = wall_start;
                wall_dragging = true;
                SetCapture(window);
                InvalidateRect(window, &area, FALSE);
            }
            return 0;
        }
        if (molecular_tool == MolecularTool::multi_select &&
            PtInRect(&area, position))
        {
            select_or_toggle_particle(window,
                pick_molecule(client_area, position));
            return 0;
        }
        if (molecule_tool_active && PtInRect(&area, position))
        {
            place_molecule(window, position);
            invalidate_simulation_ui(window, false);
            return 0;
        }
        if (PtInRect(&area, position))
        {
            if (begin_molecule_interaction(window, client_area, position))
            {
                if (molecule_dragging)
                {
                    SetCapture(window);
                }
                invalidate_simulation_ui(window, false);
                return 0;
            }
            selected_molecule_id = 0;
            invalidate_simulation_ui(window, false);
        }
    }

    if (message == WM_SETCURSOR && LOWORD(l_param) == HTCLIENT)
    {
        if (molecule_tool_active)
        {
            POINT cursor{};
            GetCursorPos(&cursor);
            ScreenToClient(window, &cursor);
            RECT client_area{};
            GetClientRect(window, &client_area);
            const RECT area = scene_area(client_area);
            SetCursor(LoadCursorW(nullptr,
                MAKEINTRESOURCEW(PtInRect(&area, cursor) ? 32515 : 32512)));
            return TRUE;
        }
        if (orbit_dragging || pan_dragging)
        {
            SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32516)));
            return TRUE;
        }
    }

    if (message == WM_MOUSEWHEEL)
    {
        RECT client_area{};
        GetClientRect(window, &client_area);
        const RECT area = scene_area(client_area);
        POINT cursor{
            static_cast<short>(LOWORD(l_param)),
            static_cast<short>(HIWORD(l_param))};
        ScreenToClient(window, &cursor);
        if (PtInRect(&area, cursor))
        {
            const double wheel_steps =
                static_cast<double>(GET_WHEEL_DELTA_WPARAM(w_param)) / WHEEL_DELTA;
            if (molecule_tool_active &&
                (LOWORD(w_param) & MK_SHIFT) != 0)
            {
                molecule_placement_height = (std::clamp)(
                    molecule_placement_height + wheel_steps * 0.25,
                    element_display_radius(selected_element_number), 50.0);
                InvalidateRect(window, &area, FALSE);
                const RECT button_area = molecule_tool_area(client_area);
                InvalidateRect(window, &button_area, FALSE);
                return 0;
            }
            camera_state.distance = (std::clamp)(
                camera_state.distance * std::pow(camera_zoom_factor, -wheel_steps),
                camera_minimum_distance, camera_maximum_distance);
            InvalidateRect(window, &area, FALSE);
        }
        return 0;
    }

    if (message == WM_TIMER && w_param == button_ripple_timer_id)
    {
        if (!button_ripple.active || button_ripple.window != window)
        {
            KillTimer(window, button_ripple_timer_id);
            return 0;
        }
        const std::uint64_t elapsed =
            GetTickCount64() - button_ripple.started_at;
        if (elapsed >= button_ripple_duration_ms)
        {
            const RECT area = button_ripple.area;
            button_ripple.active = false;
            KillTimer(window, button_ripple_timer_id);
            InvalidateRect(window, &area, FALSE);
        }
        else
        {
            InvalidateRect(window, &button_ripple.area, FALSE);
        }
        return 0;
    }

    if (message == WM_TIMER && w_param == camera_timer_id)
    {
        update_camera_motion(window);
        return 0;
    }

    if (message == WM_TIMER && w_param == button_help_timer_id)
    {
        show_delayed_button_help(window);
        return 0;
    }

    if (message == WM_TIMER && w_param == simulation_timer_id)
    {
        update_simulation(window);
        return 0;
    }

    if (message == WM_TIMER && w_param == telemetry_timer_id)
    {
        const bool memory_available = update_process_memory_usage();
        if (ram_budget_bytes != 0 && simulation_running &&
            (!memory_available || process_private_bytes >= ram_budget_bytes))
        {
            set_simulation_running(window, false);
            MessageBoxW(window, memory_available
                    ? L"Simulation paused because the configured RAM budget "
                      L"was reached. Increase the budget in OPT or remove "
                      L"molecules."
                    : L"Simulation paused because memory usage could not be "
                      L"measured while a RAM budget is active.",
                L"Memory budget", memory_available
                    ? MB_OK | MB_ICONWARNING
                    : MB_OK | MB_ICONERROR);
        }
        const ULONGLONG now = GetTickCount64();
        if (telemetry.simulation_sample_started_at == 0)
        {
            telemetry.simulation_sample_started_at = now;
            telemetry.last_simulation_step_sample =
                simulation_engine.metrics().steps;
        }
        else
        {
            const ULONGLONG elapsed = now -
                telemetry.simulation_sample_started_at;
            if (elapsed >= 500)
            {
                const std::uint64_t steps =
                    simulation_engine.metrics().steps -
                    telemetry.last_simulation_step_sample;
                telemetry.simulation_steps_per_second =
                    static_cast<double>(steps) * 1000.0 /
                    static_cast<double>(elapsed);
                telemetry.last_simulation_step_sample =
                    simulation_engine.metrics().steps;
                telemetry.simulation_sample_started_at = now;
            }
        }
        RECT client_area{};
        GetClientRect(window, &client_area);
        const RECT footer = footer_area(client_area);
        if (footer_visible)
        {
            InvalidateRect(window, &footer, FALSE);
        }
        return 0;
    }

    if (message == WM_KILLFOCUS)
    {
        stop_camera_motion(window);
        orbit_dragging = false;
        pan_dragging = false;
        if (molecule_dragging)
        {
            stop_molecule_interaction(window);
        }
        ReleaseCapture();
    }

    if (message == WM_GETMINMAXINFO)
    {
        auto* limits = reinterpret_cast<MINMAXINFO*>(l_param);
        limits->ptMinTrackSize.x = 760;
        limits->ptMinTrackSize.y = 540;
        return 0;
    }

    if (message == WM_CLOSE)
    {
        if (calculator_window != nullptr &&
            !confirm_calculator_note_discard(calculator_window))
        {
            return 0;
        }
        save_user_settings(window);
        if (calculator_window != nullptr)
        {
            DestroyWindow(calculator_window);
        }
        DestroyWindow(window);
        return 0;
    }

    if (message == WM_DESTROY)
    {
        separate_interface_windows = false;
        if (detached_settings_window != nullptr)
        {
            DestroyWindow(detached_settings_window);
            detached_settings_window = nullptr;
        }
        if (detached_interface_window != nullptr)
        {
            DestroyWindow(detached_interface_window);
            detached_interface_window = nullptr;
        }
        KillTimer(window, camera_timer_id);
        KillTimer(window, button_ripple_timer_id);
        KillTimer(window, telemetry_timer_id);
        KillTimer(window, simulation_timer_id);
        if (simulation_worker_handle != nullptr)
        {
            if (WaitForSingleObject(simulation_worker_handle, INFINITE) ==
                WAIT_OBJECT_0)
            {
                CloseHandle(simulation_worker_handle);
                delete simulation_worker_context;
            }
            simulation_worker_handle = nullptr;
            simulation_worker_context = nullptr;
        }
        if (open_gl_context != nullptr)
        {
            if (wglMakeCurrent(window_device_context, open_gl_context))
            {
                for (GLuint& sphere_list : sphere_display_lists)
                {
                    if (sphere_list != 0)
                    {
                        glDeleteLists(sphere_list, 1);
                        sphere_list = 0;
                    }
                }
                wglMakeCurrent(nullptr, nullptr);
            }
            wglDeleteContext(open_gl_context);
            open_gl_context = nullptr;
        }
        destroy_overlay_fonts();
        if (window_device_context != nullptr)
        {
            ReleaseDC(window, window_device_context);
            window_device_context = nullptr;
        }
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProcW(window, message, w_param, l_param);
}
}

int WINAPI WinMain(HINSTANCE instance, HINSTANCE, LPSTR, int show_command)
{
    using SetDpiAwarenessContextFunction = BOOL(WINAPI*)(HANDLE);
    const HMODULE user32 = GetModuleHandleW(L"user32.dll");
    const auto set_dpi_awareness_context =
        user32 == nullptr ? nullptr
        : reinterpret_cast<SetDpiAwarenessContextFunction>(
            GetProcAddress(user32, "SetProcessDpiAwarenessContext"));
    if (set_dpi_awareness_context != nullptr)
    {
        if (!set_dpi_awareness_context(
                reinterpret_cast<HANDLE>(static_cast<INT_PTR>(-4))))
        {
            SetProcessDPIAware();
        }
    }
    else
    {
        SetProcessDPIAware();
    }
    load_user_preferences();
    apply_visual_style(visual_style);
    QueryPerformanceFrequency(&performance_frequency);
    telemetry.started_at = GetTickCount64();

    WNDCLASSW window_class{};
    window_class.style = CS_OWNDC | CS_HREDRAW | CS_VREDRAW;
    window_class.lpfnWndProc = window_procedure;
    window_class.hInstance = instance;
    window_class.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    window_class.hbrBackground = nullptr;
    window_class.lpszClassName = window_class_name;

    if (RegisterClassW(&window_class) == 0)
    {
        return 1;
    }

    RECT work_area{};
    int window_x = CW_USEDEFAULT;
    int window_y = CW_USEDEFAULT;
    int window_width = 1100;
    int window_height = 760;
    if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &work_area, 0))
    {
        const int work_width = work_area.right - work_area.left;
        const int work_height = work_area.bottom - work_area.top;
        if (work_width > 0 && work_height > 0)
        {
            window_width = (std::min)(window_width, work_width * 9 / 10);
            window_height = (std::min)(window_height, work_height * 9 / 10);
            window_x = work_area.left + (work_width - window_width) / 2;
            window_y = work_area.top + (work_height - window_height) / 2;
        }
    }

    HWND window = CreateWindowExW(
        0,
        window_class_name,
        window_title,
        WS_OVERLAPPEDWINDOW,
        window_x,
        window_y,
        window_width,
        window_height,
        nullptr,
        nullptr,
        instance,
        nullptr);

    if (window == nullptr)
    {
        MessageBoxW(nullptr,
            L"Unable to initialize the 3D graphics context. OpenGL is required.",
            L"Bonderium", MB_OK | MB_ICONERROR);
        return 1;
    }

    main_window = window;
    ShowWindow(window, show_command);
    SetTimer(window, telemetry_timer_id, 100, nullptr);
    UpdateWindow(window);
    check_for_updates(window);

    MSG message{};
    int result = 0;
    while ((result = GetMessageW(&message, nullptr, 0, 0)) > 0)
    {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }

    return result == -1 ? 1 : static_cast<int>(message.wParam);
}
