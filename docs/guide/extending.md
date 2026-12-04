# Extending Sonde

Tools, resources and event sources of your own, next to the built-in ones: for
what only your application knows. The [built-in tools](tools.md) follow the
same patterns.

## Adding your own tools

A tool needs a `ToolDefinition` (name, description, argument schema) and a
handler. The description matters: it is what the AI reads to decide when and
how to use your tool, so say what the tool does, what it returns, and
anything surprising.

### A synchronous tool

The handler gets the arguments and returns a `ToolResult`:

```cpp
Sonde::ToolDefinition def;
def.name = QStringLiteral("document_stats");
def.title = QStringLiteral("Document statistics");
def.description = QStringLiteral("Word and page count of the open document.");
def.inputSchema = Sonde::Schema::object({   // #include <sonde/schema.h>
    {"includeHidden", Sonde::Schema::property(Sonde::JsonType::Boolean, "Count hidden text too (default false).")},
});
def.annotations = QJsonObject{{"readOnlyHint", true}};

mcp.addTool(def, [&doc](const QJsonObject &args) {
    if (!doc.isOpen())
        return Sonde::ToolResult::error(QStringLiteral("No document is open."));
    const bool hidden = args.value(QStringLiteral("includeHidden")).toBool(false);
    return Sonde::ToolResult::structured({{"words", doc.wordCount(hidden)},
                                          {"pages", doc.pageCount()}});
});
```

Things to know:

- **Schemas.** `inputSchema` is a JSON Schema object. The helpers in
  `<sonde/schema.h>` build the common shapes: `Schema::object(properties,
  required)`, `Schema::property(type, description)`,
  `Schema::enumProperty(values, description)`,
  `Schema::arrayProperty(items, description)` and `Schema::anyProperty(description)`.
  A plain `QJsonObject` works just as well.

- **Argument checking.** Before your handler runs, Sonde checks the arguments
  against the schema: an argument `properties` doesn't list is refused, then
  the `required` list and each property's `type` and `enum` are checked. To
  accept arguments you don't list, set `additionalProperties` to `true` (or to
  a schema); a schema with no `properties` accepts anything.
  If they don't match, the client gets an error result and your handler is not
  called. Deeper rules (ranges, string formats) are your handler's job.
- **Where it is listed.** Sonde lists an application's own tools first, in
  the order you add them, before its own. But Claude Code sorts a server's
  tools by name before the model sees them, so there the name decides: give
  the tool a name and a first sentence that say plainly what it does, so an
  agent picks `document_stats` before it reads the object tree to count
  words.
- **Errors.** Return `ToolResult::error("...")` for problems the AI should see
  and react to ("No document is open"). Don't throw exceptions: nothing in the
  Qt event loop catches them.
- **Result types.** `ToolResult::text()`, `::error()`, `::image()` (raw PNG
  or JPEG bytes) and `::structured()` (a JSON object, also sent as text).
  The builder methods (`addText`, `addImage`, `setStructuredContent`,
  `setMessage`, `setError`) let you combine them.
- **Data and a message.** Some clients, Claude Code among them, show the model
  a result's structured content and not its text. So a result with
  structured content has one source: Sonde writes its text block from it, as
  JSON. Put what the tool has to say beyond the data (a hint, a note, a
  summary) in `setMessage()`, which becomes the `$message` field:
  `ToolResult::structured({{"pages", 3}}).setMessage("2 pages are empty.")`.
  Text added beside structured content, as in
  `ToolResult::text("...").setStructuredContent(...)`, is deprecated: Sonde
  moves it into `$message`, so nothing is lost (design
  [0040](../design/0040-what-the-model-sees.md)). A declared `outputSchema`
  gets `$message` added to its properties.
- **Threads.** Handlers run on the thread that owns the `Server`, normally the
  GUI thread. That makes it safe to touch widgets, but a slow handler freezes
  your UI. Use an asynchronous tool for slow work.
- **Re-registering** a name replaces the old tool. `removeTool()` removes one.
  Connected clients are told the tool list changed.

### An asynchronous tool

Use `addAsyncTool` when the answer is not available straight away, for example
after a timer, a network reply or a background job. The handler receives a
`ToolCall` handle. Keep a copy and call `finish()` when you have the result:

```cpp
mcp.addAsyncTool(renderDef, [&renderer](const Sonde::ToolCall &call) {
    // call.context() is a QObject that lives until the call finishes, so this
    // connection is removed automatically afterwards.
    QObject::connect(&renderer, &Renderer::finished, call.context(), [call](const QImage &image) {
        QByteArray png;
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        image.save(&buffer, "PNG");
        call.finish(Sonde::ToolResult::image(png, QStringLiteral("image/png")));
    });
    call.onCancelled([&renderer] { renderer.abort(); });
    call.reportProgress(0, 100);   // only sent if the client asked for progress
    renderer.start(call.arguments());
});
```

Rules for `ToolCall`:

- Call `finish()` (or `fail()`) exactly once. Later calls are ignored.
- If every copy of the handle is destroyed without `finish()`, the client gets
  an error result. A forgotten call never leaves the client waiting forever.
- `finish()`, `fail()`, `reportProgress()` and `onCancelled()` may be called
  from any thread, so a worker thread can finish the call itself. The reply
  is sent from the server's thread, and `onCancelled` callbacks run there.
  `context()` lives on the server's thread: use it as a parent or a
  connection context only there.
- If the client cancels or disconnects, the `onCancelled` callbacks run, and
  any later `finish()` is dropped.

## Adding resources

Resources are read-only data addressed by URI. The reader function runs each
time a client reads the resource:

```cpp
mcp.addResource({QStringLiteral("app://settings"), QStringLiteral("settings"), {},
                 QStringLiteral("Current application settings"), QStringLiteral("application/json")},
                [](const QString &) {
                    return Sonde::ResourceContents::fromText(settingsAsJson(), QStringLiteral("application/json"));
                });

// When the data changes, tell subscribed clients:
mcp.notifyResourceUpdated(QStringLiteral("app://settings"));
```

The five fields of `ResourceDefinition` are, in order: `uri`, `name`,
`title`, `description` and `mimeType`. Use `ResourceContents::fromBlob()` for
binary data.

Many AI clients use tools much more than resources. If you want an agent to
read some data, a read-only tool is often the more reliable choice.

## Adding your own event sources

An `EventSource` is a named stream of events. Use one for anything you want an
agent to be able to read or wait for, such as network requests, database
queries or state changes:

```cpp
auto *net = new Sonde::EventSource(QStringLiteral("network"),
                                   QStringLiteral("HTTP requests made by the app"));
mcp.addEventSource(net);   // the server takes ownership

// Anywhere, from any thread:
net->emitEvent(Sonde::LogLevel::Warning, QStringLiteral("Request timed out"),
               QStringLiteral("api"), {{"url", url.toString()}, {"ms", 30000}});
```

`emitEvent()` records the event on the calling thread, so it is buffered at
once, even while the main thread is blocked. If you connect to
`eventOccurred` yourself, connect with a context object to receive it on that
object's thread: it is emitted on the thread that called `emitEvent()`. Don't
destroy a source while another thread may still emit on it.

The agent can then call `event_wait` with `sources: ["network"]` and
`minLevel: "warning"`. Set the description before calling `addEventSource`,
because it is copied into the tool descriptions at that point.

## Showing things that aren't QObjects

The tools see QObjects. To show something that isn't one, such as the
parts an item paints, an entity in a system of your own, or a message
decoded from your protocol, give it a **stand-in**: a QObject that Sonde
keeps for it, with its class, name, properties and place on screen (design
[0052](../design/0052-objects-that-arent-qobjects.md)). Every tool then
works on it: `object_tree`, specs, `object_inspect`, `object_set`,
`object_at`, the input tools and screenshots.

Return stand-ins from a children provider, below the object they belong
to:

```cpp
#include <sonde/objecttree.h>
#include <sonde/standin.h>

Sonde::ObjectTree::addChildrenProvider("myapp.label-fields", [](QObject *o) -> std::optional<QObjectList> {
    Label *label = labelFor(o);          // your own lookup; std::nullopt if o isn't a label
    if (!label)
        return std::nullopt;
    QObjectList fields;
    for (const Field &f : label->fields()) {
        Sonde::StandInFacts facts;
        facts.className = "LabelField";
        facts.objectName = f.name;
        facts.properties = [label, id = f.id] { return QVariantMap{{"text", label->text(id)}}; };
        facts.setProperty = [label, id = f.id](const QString &name, const QVariant &v) {
            return name == "text" && label->setText(id, v.toString());
        };
        facts.rect = [label, id = f.id] { return label->rectOf(id); }; // in the label's coordinates
        fields << Sonde::ObjectTree::standIn(o, f.id, facts);
    }
    return fields;
});
```

- `standIn(parent, key, facts)` gives the same stand-in each time while
  the thing lives, so its id stays the same. When your provider stops
  returning it, it goes, and its id is no longer found.
- `properties` is read each time the tree is walked; `setProperty` is
  what `object_set` calls; `rect` places it within its parent, so the
  input tools can click it and `object_at` find it.
- A stand-in's children are what every provider gives for it, together:
  you can add your own below Sonde's stand-ins for Graphics View items.
- Nothing in it needs RTTI or exceptions.

**Graphics View items** get stand-ins from Sonde. To name an item class of
yours (without RTTI, Sonde can't know it), register its `type()`:

```cpp
Sonde::nameGraphicsItemType(FlightLabel::Type, "FlightLabel");
```

[examples/graphics-scene](../../examples/graphics-scene/) does both.

