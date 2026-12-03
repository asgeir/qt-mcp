// Declarations for `sonde run` scripts (design 0035), written by `sonde types` from the
// application's tools. Keep this file next to the scripts, with a jsconfig.json, and an
// editor with a TypeScript service completes and checks them (add // @ts-check at the top).

/** What a tool returns: its structured result, its text, and the files its images were saved to. */
interface SondeResult {
    /** What the tool says beyond its data: a hint, a note or a summary (design 0040). */
    $message?: string;
    /** The text the tool answered with: for a tool with structured data, that data as JSON. */
    text: string;
    /** The files its images were saved to (sonde-N.png). */
    images: string[];
    /** For a tool that checks or waits: whether the condition was met. */
    met?: boolean;
    [key: string]: unknown;
}

/** A tool refused, or the application couldn't be reached. Uncaught, it ends the script with exit status 1. */
declare class ToolError extends Error {
    /** The tool's result, if it answered. */
    result?: SondeResult;
}

/**
 * Fails the script, with exit status 4, if `value` is a result whose `met` is false, or is
 * otherwise false. Returns `value`.
 */
declare function check<T>(value: T, message?: string): T;

/** Prints a line on standard error; values that aren't strings as JSON. */
declare function log(...values: unknown[]): void;

/** Waits `ms` milliseconds. Prefer state_wait and event_wait, which wait only as long as needed. */
declare function sleep(ms: number): void;

/** The script's own arguments: what follows its file name in `sonde run SCRIPT ARG...`. */
declare const args: string[];

/** Builds and starts the application, as `sonde start` does, and waits until it is ready. A failed build ends the script with exit status 2. The application is stopped when the script ends. */
declare function start(): void;

/** The same as start(). */
declare function restart(): void;

/** Stops the application, as `sonde stop` does. */
declare function stop(): void;

interface ActionListArgs {
    /** Only actions whose text contains this (case-insensitive). */
    text?: string;
    /** Only this window's actions. */
    window?: string;
}
/** List the application's commands: every QAction and Qt Quick Controls Action, closed menus included, with its id, text, shortcut, menu path (location) and state. Separators and entries that open menus are left out. Run one with object_invoke method 'trigger' (no menu opens; a disabled one does nothing) or with input_keys and its shortcut. Read the text before triggering anything that deletes, quits or overwrites. */
declare function action_list(args?: ActionListArgs): SondeResult;

interface AppInfoArgs {
}
/** Application name/version, process id, Qt version, platform, screens, focus window and focused object. Also which build this is: the executable's path, the working directory, the instance key and the endpoints it listens on. With several checkouts, check that the executable is in yours. */
declare function app_info(args?: AppInfoArgs): SondeResult;

interface AppStallArmArgs {
    /** Give up after (default, at most 60000). */
    forMs?: number;
    /** Between samples (default 100). */
    intervalMs?: number;
    /** Default 50, at most 100. */
    maxSamples?: number;
    /** From this long (default 100). */
    thresholdMs?: number;
}
/** Before an action expected to freeze the main thread: sample its stack often, and from shorter stalls, during the next stall. Then act and event_wait on source 'stalls'. */
declare function app_stall_arm(args?: AppStallArmArgs): SondeResult;

interface AppStatusArgs {
}
/** Whether the main thread is responding; if not, how long it has been blocked, how many tool calls wait for it, and the last few blocks that ended. With SONDE_THREADED=1 it answers even while the main thread is blocked: use it when other tools time out with "has not responded". */
declare function app_status(args?: AppStatusArgs): SondeResult;

interface EventReadArgs {
    /** Substring of the message or category (case-insensitive). */
    contains?: string;
    /** Maximum events to return (default 100, max 2000). */
    limit?: number;
    /** Lowest level (default debug). */
    minLevel?: "debug" | "info" | "notice" | "warning" | "error" | "critical" | "alert" | "emergency";
    /** Regular expression on the message or category. */
    regex?: string;
    /** Only events after this sequence number, oldest first (pass a previous lastSequence to tail); without it, the newest. */
    sinceSequence?: number;
    /** Only these sources (default: all). */
    sources?: ("stalls" | "log" | "signals")[];
}
/** Read buffered application events (newest last), each with its sequence, time, level, source, category and message. Sources: stalls (times the main thread was blocked for more than 250 ms); log (Qt log output (qDebug/qInfo/qWarning/qCritical, including categorized logging)); signals (emissions of signals watched with signal_watch). */
declare function event_read(args?: EventReadArgs): SondeResult;

interface EventWaitArgs {
    /** Substring of the message or category (case-insensitive). */
    contains?: string;
    /** Maximum events to return (default 100, max 2000). */
    limit?: number;
    /** Lowest level (default debug). */
    minLevel?: "debug" | "info" | "notice" | "warning" | "error" | "critical" | "alert" | "emergency";
    /** Regular expression on the message or category. */
    regex?: string;
    /** Only events after this sequence number (default: only those after the call). */
    sinceSequence?: number;
    /** Only these sources (default: all). */
    sources?: ("stalls" | "log" | "signals")[];
    /** Longest wait (default 10000, at most 300000). */
    timeoutMs?: number;
}
/** Wait until an event matching the filter occurs, and return the matching events: note lastSequence (from event_read or another tool's reply), act, then give it as sinceSequence. Sources and filters as for event_read. */
declare function event_wait(args?: EventWaitArgs): SondeResult;

interface InputClickArgs {
    /** Mouse button (default left). */
    button?: "left" | "right" | "middle" | "back" | "forward";
    /** 1 click, 2 double-click, 3 triple-click (default 1). */
    count?: number;
    /** Modifier keys held during it. */
    modifiers?: ("shift" | "ctrl" | "alt" | "meta")[];
    /** Object spec to target: its center, or x/y from its top-left corner. */
    object?: string;
    /** Settle time in ms (default 100; 0 replies at once). */
    settleMs?: number;
    /** Window (default: the focused one). */
    window?: string;
    /** X in window coordinates. */
    x?: number;
    /** Y in window coordinates. */
    y?: number;
}
/** Click (or double-click) at a window coordinate or on an object. The reply says what was under the pointer and which objects received the press, in order. */
declare function input_click(args?: InputClickArgs): SondeResult;

interface InputDragArgs {
    /** Mouse button (default left). */
    button?: "left" | "right" | "middle";
    /** Modifier keys held during it. */
    modifiers?: ("shift" | "ctrl" | "alt" | "meta")[];
    /** Object spec to target: its center, or x/y from its top-left corner. */
    object?: string;
    /** Settle time in ms (default 100; 0 replies at once). */
    settleMs?: number;
    /** Intermediate moves (default 10). */
    steps?: number;
    /** Object spec of the drop target (its center). */
    toObject?: string;
    /** End X in window coordinates. */
    toX?: number;
    /** End Y in window coordinates. */
    toY?: number;
    /** Window (default: the focused one). */
    window?: string;
    /** X in window coordinates. */
    x?: number;
    /** Y in window coordinates. */
    y?: number;
}
/** Press at a point, move to another in steps, and release: for sliders, scrollbars, splitters, selections and dragging items. Both points must be in one window; native drag and drop (QDrag) can't be driven. */
declare function input_drag(args?: InputDragArgs): SondeResult;

interface InputKeysArgs {
    /** Key sequence. */
    keys: string;
    /** Object spec to focus first (optional). */
    object?: string;
    /** Times to press it (default 1). */
    repeat?: number;
    /** Settle time in ms (default 100; 0 replies at once). */
    settleMs?: number;
    /** Window (default: the focused one). */
    window?: string;
}
/** Press a key or key combination in QKeySequence syntax: 'Return', 'Escape', 'Tab', 'PgDown', 'F5', 'Ctrl+S', 'Shift+Tab', or a sequence such as 'Ctrl+K, Ctrl+C'. 'Ctrl' is Qt's ControlModifier (Command on macOS), so it matches the application's shortcuts, which fire. Keys go to the target window's focused object; the reply says which objects, or which shortcut, took them. */
declare function input_keys(args: InputKeysArgs): SondeResult;

interface InputMoveArgs {
    /** Modifier keys held during it. */
    modifiers?: ("shift" | "ctrl" | "alt" | "meta")[];
    /** Object spec to target: its center, or x/y from its top-left corner. */
    object?: string;
    /** Settle time in ms (default 100; 0 replies at once). */
    settleMs?: number;
    /** Window (default: the focused one). */
    window?: string;
    /** X in window coordinates. */
    x?: number;
    /** Y in window coordinates. */
    y?: number;
}
/** Move the pointer (hover) to a window coordinate or an object. Buttons pressed earlier stay pressed. */
declare function input_move(args?: InputMoveArgs): SondeResult;

interface InputScrollArgs {
    /** Notches; positive scrolls right (default 0, at most 1000). */
    deltaX?: number;
    /** Notches; positive scrolls down (default 0, at most 1000). */
    deltaY?: number;
    /** Modifier keys held during it. */
    modifiers?: ("shift" | "ctrl" | "alt" | "meta")[];
    /** Object spec to target: its center, or x/y from its top-left corner. */
    object?: string;
    /** Settle time in ms (default 100; 0 replies at once). */
    settleMs?: number;
    /** Window (default: the focused one). */
    window?: string;
    /** X in window coordinates. */
    x?: number;
    /** Y in window coordinates. */
    y?: number;
}
/** Turn the mouse wheel over a window coordinate or an object. The reply says which objects received it. */
declare function input_scroll(args?: InputScrollArgs): SondeResult;

interface InputTextArgs {
    /** Object spec to focus first (optional). */
    object?: string;
    /** Settle time in ms (default 100; 0 replies at once). */
    settleMs?: number;
    /** Text to type. */
    text: string;
    /** Window (default: the focused one). */
    window?: string;
}
/** Type text into the focused object as key events ('\n' presses Return, '\t' Tab). Give object to focus a field first. */
declare function input_text(args: InputTextArgs): SondeResult;

interface LayoutExplainArgs {
    /** Object spec. */
    object: string;
}
/** Why a widget or Qt Quick item has its size and place: why it is too small, cut off, hidden or overlapped. The findings come first, as its message. Shows size hints, policies and layouts for widgets; geometry, anchors, implicit size, z and clipping for items; and what covers it. */
declare function layout_explain(args: LayoutExplainArgs): SondeResult;

interface LayoutOverflowArgs {
    /** Levels to search (default 32). */
    depth?: number;
    /** Most items listed (default 50). */
    maxItems?: number;
    /** Object spec of the panel or window to check. */
    object: string;
    /** Include overflow that scrolling can reach (default false). */
    scrollable?: boolean;
    /** Ignore up to this many pixels (default 0.5). */
    tolerance?: number;
}
/** Which widgets or Qt Quick items below an object stick out of it: the side, how far, why (a negative position or margin, larger than the parent) and whether they are clipped. Lists the items that cause it, not their descendants, then open popups that run off their window or screen. Overflow a scrolling view can reach is left out unless scrollable is true. */
declare function layout_overflow(args: LayoutOverflowArgs): SondeResult;

interface ModelLocateArgs {
    /** Column (default 0). */
    column?: number;
    /** A header section instead: column's or row's. */
    header?: "horizontal" | "vertical";
    /** Object spec of a view (item view, combo box, Qt Quick ListView, GridView or TableView) or of a model. */
    object: string;
    /** For trees: the row path to the parent, e.g. [2, 0] (default: the top level). */
    parent?: number[];
    /** Row. */
    row?: number;
    /** Scroll it into view first (default true). */
    scroll?: boolean;
}
/** Where a cell of a view is on screen, in window coordinates, for input_click and input_drag. Scrolls it into view first unless scroll is false. Works for widget item views and for Qt Quick ListView, GridView and TableView. */
declare function model_locate(args: ModelLocateArgs): SondeResult;

interface ModelReadArgs {
    /** Only these columns, by number or header text. */
    columns?: unknown[];
    /** Only rows with this in some column's display text (case-insensitive). */
    find?: string;
    /** Object spec of a view (item view, combo box, Qt Quick ListView, GridView or TableView) or of a model. */
    object: string;
    /** For trees: the row path to the parent, e.g. [2, 0] (default: the top level). */
    parent?: number[];
    /** Roles to read: display, edit, toolTip, checkState, decoration, ... or the model's own role names (default: display and the model's own). */
    roles?: string[];
    /** First row (default 0). */
    row?: number;
    /** Rows to read (default 50, at most 500). */
    rows?: number;
}
/** Read an item model, through the view that shows it or directly: row and column counts, headers, and a range of rows. Each cell gives its display text and the model's own roles, unless roles says otherwise. 'find' keeps the rows that contain it; for trees, 'parent' picks the rows under an item. */
declare function model_read(args: ModelReadArgs): SondeResult;

interface ObjectAtArgs {
    /** Window (default: the focused one). */
    window?: string;
    /** X in window coordinates. */
    x: number;
    /** Y in window coordinates. */
    y: number;
}
/** The deepest widget or Qt Quick item at a window coordinate, with its ancestors. */
declare function object_at(args: ObjectAtArgs): SondeResult;

interface ObjectInspectArgs {
    /** Only names containing this, any case. */
    filter?: string;
    /** Include signals, slots and invokables (default true). */
    methods?: boolean;
    /** Object spec. */
    object: string;
}
/** An object's class hierarchy, properties with their values, signals, slots and invokable methods. A BINDABLE C++ property set by a binding is marked (bound); for properties declared in QML, use qml_binding. */
declare function object_inspect(args: ObjectInspectArgs): SondeResult;

interface ObjectInvokeArgs {
    /** Arguments (default none). */
    args?: unknown[];
    /** Method name (without signature). */
    method: string;
    /** Object spec. */
    object: string;
}
/** Call a slot, signal or Q_INVOKABLE method of an object, e.g. 'click', 'close' or 'setCurrentIndex', with up to 10 arguments converted from JSON. For a QModelIndex, give a cell of the view's model: {row, column, parent}. */
declare function object_invoke(args: ObjectInvokeArgs): SondeResult;

interface ObjectSetArgs {
    /** Object spec. */
    object: string;
    /** Property name. */
    property: string;
    /** New value (any JSON type). */
    value: unknown;
}
/** Set a property of an object. The value is JSON: a number, string or boolean, an enum key name, {x, y, width, height} for geometry, or an object spec for a QObject* property. An unknown name creates a dynamic property. */
declare function object_set(args: ObjectSetArgs): SondeResult;

interface ObjectTreeArgs {
    /** Only objects of this class or a subclass, e.g. 'QAction', or of a type written in QML, e.g. 'ControlPanel'. */
    className?: string;
    /** Most levels (default 8; with className, only matches count). */
    depth?: number;
    /** Most lines (default 500). */
    maxNodes?: number;
    /** Object spec to start from (optional). */
    root?: string;
    /** Skip hidden objects and what is below them (default true, but false with className). */
    visibleOnly?: boolean;
}
/** The QObject tree, as indented lines '@id Class#objectName text="..."', from the top-level windows and the application object, or from root. Hidden subtrees (closed menus, dialogs) are skipped unless visibleOnly is false, and listed at the end. */
declare function object_tree(args?: ObjectTreeArgs): SondeResult;

interface SignalTraceStartArgs {
    /** How many levels below the root (default: all; 0 is the root alone). */
    depth?: number;
    /** Ends by itself after this (default 5000, at most 60000). */
    durationMs?: number;
    /** Leave out signals whose name matches this regular expression. */
    exclude?: string;
    /** Object spec of the root, or 'all'. */
    object: string;
    /** Only signals whose name matches this regular expression, e.g. 'clicked|.*Changed'. */
    signals?: string;
}
/** Record every signal an object and the objects below it emit, without naming them first: to see what fires when you act. Start it, act, then call signal_trace_stop for a summary by object and signal. Each emission is also an event (source 'signals', category 'trace'). 'all' traces everything and is costly: prefer a window or a view, and narrow it with depth, signals or exclude. To check one known signal, use signal_watch. */
declare function signal_trace_start(args: SignalTraceStartArgs): SondeResult;

interface SignalTraceStopArgs {
    /** Trace id from signal_trace_start. */
    trace: number;
}
/** End a trace and return its summary: each signal that fired, by object, with its count and its first and last emission, in order. For a trace that already ended, the summary again. */
declare function signal_trace_stop(args: SignalTraceStopArgs): SondeResult;

interface SignalUnwatchArgs {
    /** End every watch (default false). */
    all?: boolean;
    /** Watch id from signal_watch. */
    watch?: number;
}
/** End a watch started with signal_watch, or all of them. */
declare function signal_unwatch(args?: SignalUnwatchArgs): SondeResult;

interface SignalWatchArgs {
    /** Object spec. */
    object: string;
    /** Signal name (every overload) or signature, e.g. 'valueChanged(int)'. */
    signal: string;
}
/** Record each emission of one signal as an event (source 'signals'), with its arguments, e.g. to check that a click emits clicked(). Returns a watch id and lastSequence: act, then call event_wait with sources=['signals'] and that sinceSequence. Lasts until signal_unwatch or until the object goes; at most 64. To find out which signals fire, use signal_trace_start. */
declare function signal_watch(args: SignalWatchArgs): SondeResult;

interface StateDiffArgs {
    /** Snapshot name, e.g. 's1'. */
    from: string;
    /** Property names to leave out, e.g. ['geometry']. */
    ignore?: string[];
    /** Most changes to list (default 200, at most 2000). */
    maxChanges?: number;
    /** Later snapshot to compare with (default: now). */
    to?: string;
}
/** Show what changed between a snapshot and now (or another snapshot): objects created (+), destroyed (-), and properties whose value changed (~ object: property old -> new). 'ignore' leaves out noisy properties. */
declare function state_diff(args: StateDiffArgs): SondeResult;

interface StateSnapshotArgs {
    /** Most objects to record (default 2000, at most 10000). */
    maxObjects?: number;
    /** Object spec to start from (default: the whole tree). */
    root?: string;
}
/** Record every object in the tree (or under 'root') and its readable properties, so state_diff can show what an action changed. Hidden objects are included. Snapshots are kept on the server (the 5 most recent), named s1, s2, ... */
declare function state_snapshot(args?: StateSnapshotArgs): SondeResult;

interface StateWaitArgs {
    /** Until the property (text or list) contains this. */
    contains?: unknown;
    /** Until the property equals this plain JSON value ("", not "\"\""). */
    equals?: unknown;
    /** Until an object matches this spec. */
    exists?: string;
    /** Until no object matches this spec. */
    gone?: string;
    /** Until the property differs from this value. */
    notEquals?: unknown;
    /** Object spec whose property to watch. */
    object?: string;
    /** Property name, e.g. 'enabled' or 'text'. */
    property?: string;
    /** Longest wait (default 5000, at most 60000). */
    timeoutMs?: number;
}
/** Wait until a condition holds, instead of sleeping: a property has a value (object and property, with equals, notEquals or contains; with none of them, until it is true, non-zero or non-empty), an object exists (exists), or none is left (gone). Objects are looked up again each time. A timeout isn't an error: the reply says met=false and what it saw last. */
declare function state_wait(args?: StateWaitArgs): SondeResult;

interface WindowListArgs {
    /** Include hidden windows (default false). */
    includeHidden?: boolean;
}
/** Top-level windows: id, class, title, type, geometry, visibility and focus. */
declare function window_list(args?: WindowListArgs): SondeResult;

interface WindowResizeArgs {
    /** New height (default: as now). */
    height?: number;
    /** Time in ms to let layouts settle (default 100). */
    settleMs?: number;
    /** New width (default: as now). */
    width?: number;
    /** Window (default: the focused one). */
    window?: string;
}
/** Resize a top-level window, wait for its layouts to settle, and reply with the size before and after: to check the UI at other sizes (then layout_explain, window_screenshot, or state_snapshot before and state_diff after). */
declare function window_resize(args?: WindowResizeArgs): SondeResult;

interface WindowScreenshotArgs {
    /** Image format (default png). */
    format?: "png" | "jpeg";
    /** Longest edge; a larger capture is scaled down (default 1568). */
    maxSize?: number;
    /** Object spec to crop to (optional). */
    object?: string;
    /** JPEG quality 1-100 (default 85). */
    quality?: number;
    /** Window (default: the focused one). */
    window?: string;
}
/** Capture a window, or one object in it, as an image. The application draws it, so a covered window works too. Popups in their own window (combo box lists, menus) aren't in it; the reply names their windows. Crop with 'object' to keep it small. */
declare function window_screenshot(args?: WindowScreenshotArgs): SondeResult;
