# Built-in Scene Tools

Every `GLFWSceneWindow` comes with a set of ready-made tools: a main menu, panels for the camera, scene and effects, keyboard shortcuts, and a list of those shortcuts. You get all of this without writing any UI code. This page describes what is there and how to extend it.

The tools stay out of the way of the picture: the menu bar is hidden at first, and a small button at the top of the window leads to it. Press **?** for a list of every shortcut.

## Built-in panels

The window creates these panels at startup, hidden. Open them with a key, from the main menu, or from code:

| Panel | Key | From code | What it does |
|-------|-----|-----------|--------------|
| Camera | **V** | `showCameraWindow()` | Camera position, target and projection, with zoom to extent |
| Scene Inspector | **S** | `showSceneInspector()` | Tree of every node in the scene; select a node to see and edit its properties |
| Effect Inspector | **E** | `showEffectInspector()` | Every [post-processing effect](../effects/index.md): enable, reorder and tweak |
| Scene Control Panel | | `showControlPanel()` | Axis and grid visibility, axis length, grid ticks and spacing |
| Grid snap dialog | **Ctrl+G** | `showGridSnapDialog()` | Value that the 3D cursor snaps to |

Other keys act on the view directly:

| Key | Does |
|-----|------|
| **A** | Toggles the axis |
| **G** | Toggles the grid |
| **C** | Toggles the 3D cursor |
| **H** | Toggles the headlight |
| **F** | Zooms to the extent of the scene |
| **Ctrl+R** | Resets the view |
| **Ctrl+M** | Hides or shows the main menu |
| **?** | Opens or closes the list of shortcuts |
| **1**-**9**, **0** | Restores a camera view saved with **Ctrl+1**-**9**, **Ctrl+0** |

The keys react when pressed, not while held. The letter keys work without Ctrl, Alt or Cmd (so **Ctrl+G** opens only the snap dialog), and none of them fire while you type in a text field of a panel. **?** is a character rather than a key, so it works whatever the keyboard layout. Your own `onKey()` still receives every key: pick keys that are not in these tables.

The panels are meant for development: they let you explore and tune a scene while it runs. Once you have found good values, write them into your code.

## The main menu

The main menu bar has **File**, **View**, **Windows** and **Help** menus. The View menu contains zoom to extent, reset and save view, the panels above, and toggles for the headlight, axis, grid and cursor. Windows lists the panels your application added with `addUiWindow()`; Help opens the list of shortcuts.

The bar is hidden when the window opens, so nothing covers the scene. While it is hidden, a small button with three bars sits in the top-left corner of the window: faint while the mouse rests, brighter when it moves, fully visible under the mouse. Click it, or press **Ctrl+M**, to show the menu; **Ctrl+M** or View > Main menu hides it again. The button needs no keyboard, so it also works in the browser and on touch screens.

From code:

```cpp
showMainMenu();               // start with the menu bar visible (in onSetup())
hideMainMenu();
setMenuButtonVisible(false);  // no button either: a clean picture for presentations
```

Screenshots taken without UI (`IVF2_SCREENSHOT_UI=0`, as the visual tests do) never show the menu, the button or panels.

## The startup screen

While `onSetup()` runs, the window shows a loading screen instead of staying empty: a spinner, "Loading scene" and the last three log messages, the newest brightest, with warnings in amber and errors in red. It is redrawn as messages are logged, and the window can be moved and closed meanwhile; input reaches your application only once setup has finished. Log a line before a step that takes a while, so the user sees what is going on:

```cpp
int onSetup() override
{
    ivf::logInfo("Loading terrain (2 million triangles)", "Terrain");
    ...
}
```

To give the user time to read the messages, `setStartupDelay(seconds)` (or `IVF2_STARTUP_DELAY=seconds`) keeps the screen after a successful setup: it says "Scene loaded", lists the messages that fit and counts the delay down with a bar; a click or key press continues at once. Time stands still meanwhile, so animations and physics start when the scene appears. The default is no delay.

If `onSetup()` returns an error, the window does not close: it shows "Could not load the scene" with the recent messages, the error among them, and a Quit button (or Esc). The program still exits with the setup's error code.

The spinner turns when the screen is redrawn, that is when a message arrives: during a long step that logs nothing it stands still. The screen is not shown for hidden windows, with `IVF2_EXIT_AFTER_FRAMES` (scripted runs and visual tests) or in the browser, where the page shows its own loading text. `setStartupScreen(false)` in the constructor turns it off, `IVF2_STARTUP_SCREEN=0` for every window; a plain `GLFWWindow` can turn it on with `setStartupScreen(true)`.

## Listing your shortcuts

**?** (or Help > Keyboard shortcuts) opens a window that lists every shortcut: your application's first, then the mouse controls, the view keys and the window keys above. Add your own in `onSetup()`:

```cpp
addShortcutHelp("Space", "Throw a ball");
addShortcutHelp("Left drag on a body", "Drag it");
addShortcutHelp("1-5", "Presets", "Scenes");   // a group of its own (default: "Application")
```

Groups appear in the order you first use them. Adding the same keys to a group again replaces the description, so a shortcut whose meaning changes can be updated. `showShortcuts()`, `hideShortcuts()` and `toggleShortcuts()` open and close the window from code, and `shortcutsWindow()` gives access to it. The window is a `ShortcutsWindow`, which you can also use in your own windows.

### Adding your own menu items

Override `onAddMenuItems()`. It is called once for each built-in menu while the menu bar is being built, so check the menu name:

```cpp
void onAddMenuItems(ivfui::UiMenu *menu) override
{
    if (menu->name() == "File")
    {
        menu->addItem(ivfui::UiMenuItem::create("Open...", "CTRL+O", [this]() { onOpen(); }));
        menu->addSeparator();
    }
    if (menu->name() == "View")
    {
        menu->addItem(ivfui::UiMenuItem::create(
            "Wireframe", "",
            [this]() { m_wireframe = !m_wireframe; },   // action
            [this]() { return m_wireframe; }));          // shows a check mark when true
    }
}
```

The shortcut text is only displayed in the menu; handle the key itself in `onKey()`, and list it with `addShortcutHelp()`.

## Inspecting your own objects

The Scene Inspector and Effect Inspector show properties of objects that implement `PropertyInspectable`. All nodes, effects and deformers already do. To inspect one particular object in its own window, use an `ObjectInspector`:

```cpp
auto inspector = ivfui::ObjectInspector::create("Twist");
inspector->setObject(m_twistDeformer);
inspector->setVisible(true);
addUiWindow(inspector);
```

React to edits with a callback, for example to reapply deformers only when something changed:

```cpp
inspector->setPropertyChangedCallback([this](const std::string &name) {
    m_shape->applyDeformers();
});
```

To make your own classes inspectable, see [Custom UI](custom_ui.md#making-your-classes-inspectable).

## Reacting to the scene inspector

To find out which node the user picked in the Scene Inspector, create your own inspector and add a selection callback:

```cpp
auto inspector = ivfui::SceneInspector::create("Objects");
inspector->setRootNode(scene());
inspector->setOnNodeSelected([this](std::shared_ptr<ivf::Node> node) {
    m_selected = node;
});
addUiWindow(inspector);
```

`setShowInvisibleNodes()`, `setShowNodeTypes()` and `setShowObjectIds()` control what the tree shows.

## Related

- [UI Windows](ui_windows.md) — creating your own panels
- [Ready-made Widgets](widgets.md)
- [Scene Window](scene_window.md)
