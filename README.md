<br />
<div align="center">
  <img src="web/public/logo.svg" width="96" alt="WODDS logo" />

  ### WODDS - Workspace For OpenDDS Web

  Publish and monitor OpenDDS topics from your browser.

  ![License](https://img.shields.io/badge/license-MIT-f0b03e)
  ![OpenDDS](https://img.shields.io/badge/OpenDDS-3.29-3f7fb8)
  ![Vue](https://img.shields.io/badge/Vue-3-3fa56f)
</div>

<br />

WODDS Web is the browser version of [WODDS](../wodds). A single headless server (`wodds-server`) talks to DDS, and the UI runs in any browser on the network, so there is nothing to install on the machines that only need to look at a topic.

The server **discovers the topics of the domain by itself**. Start it next to your applications and every topic they publish or subscribe shows up in the sidebar, with its type and QoS. There is no IDL file to copy and nothing to rebuild.

Several people can use it at the same time. Each browser tab is its own session with its own DataReaders, so what one person monitors never affects anyone else.

![WODDS Web in dark mode, publishing at 1 Hz](docs/preview-dark.png)

## Features

- **Automatic discovery**: the sidebar lists every topic that another application uses, as soon as it is found
- **Tabs**: click a topic to open it in a tab; only the open tabs listen, so a domain with many busy topics costs nothing until you look at one
- **Monitor in real time**: samples are pushed to the browser the moment OpenDDS delivers them, also for the tabs in the background
- **Publish** a JSON sample once, or continuously at up to 100 Hz; the editor starts with the default JSON of the discovered type
- **Lock / unlock** a Monitor to freeze what is on screen, and view samples as a table or as read-only JSON with one-click copy
- **Import** a `.json` file straight into the editor, or save a topic with its JSON and frequency to a file
- **QoS at a glance**: reliability, durability and liveliness, copied from the application that uses the topic
- **Type conflict warning**: a `!` marks a topic that applications use with different type structures
- **Flexible layout**: hide the sidebar, the Publisher or the Monitor, and drag the splitters
- **Light and dark mode**

<details>
<summary>Light mode</summary>
<br />

![WODDS Web in light mode](docs/preview-light.png)

</details>

## Run it

### With Docker

```bash
docker build -t wodds-web:latest .
```

```bash
./run-wodds-server.sh <docker-network> <path-to-rtps.ini> [port] [image] [container-name]
```

### From source

You need **OpenDDS 3.29** (with RapidJSON support), **CMake** ≥ 3.31, a **C++17 compiler**, **Python 3** and **Node.js** ≥ 22.

```bash
source <path-to-OpenDDS>/setenv.sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)
```

```bash
cd web && npm install && npm run build
```

`wodds-server` reads `../rtps.ini`, `../topics.yaml` and `../web/dist`, so start it from inside `build/`:

```bash
cd build && ./wodds-server
```

Then open `http://localhost:6968`. Set `WODDS_PORT` to use another port.

The server joins **domain 0**. `rtps.ini` must give it a discovery setup that reaches your applications.

## Automatic discovery

### Using it

1. **Open the page.** The sidebar fills with the topics found in the domain. Nothing is listening yet.
2. **Click a topic.** It opens in a tab and the server creates a DataReader for it. Samples appear in the Monitor.
3. **Open more topics.** Every open tab keeps listening in the background, so its history is there when you come back.
4. **Close a tab** to stop listening. If the tab is publishing, that stops too.

Right-click a tab for more:

| Menu | Action |
| --- | --- |
| Reload tab | Start over with a new DataReader and an empty Monitor |
| Close other tabs | Close every tab except this one |
| Close all tabs | Close every tab |

The refresh button at the top of the sidebar restarts discovery from scratch. Use it to drop the topics of an application that crashed. It closes the tabs of every connected browser.

### How it works

- The server watches the publications and subscriptions that other applications announce in the domain.
- For each new topic it asks the remote application for the complete type structure (XTypes), then builds a dynamic type from it. No generated code is involved.
- QoS and partition are copied from the remote endpoint, so the server's own writer and readers match it.
- One DataWriter per topic is shared by every session. DataReaders are created per tab and deleted when the tab closes.

### Limitations

- **A topic needs complete type information.** It stays hidden until one of its applications sends the full type structure. Applications that only learned the type from discovery themselves (e.g. opendds-monitor) cannot provide it.
- **Only applications that are alive are found.** A topic appears once an application publishes or subscribes to it.
- **One type structure per topic.** When applications disagree on the type, the server uses one of them; the others do not exchange samples with it.
- **Open tabs are not saved.** They are gone after a page reload or a refresh of the topics.

## Manual topics

The switch in the top right opens `/manual`, the older mode: the topics come from `topics.yaml` and are compiled in. Use it for a topic that no running application provides yet.

1. Put the IDL file in `idl/` (one topic per file).
2. List the topic and its QoS in `topics.yaml`.
3. Rebuild. `generate.py` runs during the build and wires the new type in.

```yaml
- name: Foo
  idlFileName: Foo
  qos:
    reliability:
      kind: reliable
    durability:
      kind: transient
```

On this page you create the sections yourself, pick a topic for each one, and they are saved in the browser. Every section listens to its topic as soon as it exists.

## Keyboard shortcuts

| Shortcut | Action |
| --- | --- |
| `Ctrl` + `Enter` | Send once |
| `Ctrl` + `Shift` + `Enter` | Start / stop publish |
| `Ctrl` + `P` | Search topic / section |
| `Ctrl` + `B` | Show / hide sidebar |

## Develop

With `wodds-server` running on port 6968, start the UI with hot reload:

```bash
cd web && npm run dev
```

```
.
├── idl/                 # Manual page: IDL type definitions (one topic per file)
├── topics.yaml          # Manual page: topics to create + their QoS
├── rtps.ini             # OpenDDS domain participant / transport config
├── generate.py          # Manual page: generates src/generated.hpp from idl/
├── src/
│   ├── server.cpp       # HTTP + WebSocket server, sessions, publish, one DataReader + listener per tab / section
│   ├── discovery.hpp    # Automatic discovery: finds the topics of the domain and builds their dynamic types
│   ├── core.hpp         # Manual page: topic loading (one writer per topic, readers are created on demand)
│   ├── publish.hpp      # JSON array -> samples
│   └── qos.hpp          # QoS parsing (topics.yaml) and labels
├── web/                 # Browser UI (Vue 3, TypeScript, Tailwind CSS)
├── fonts/               # Inter and JetBrains Mono, bundled into the web UI
└── third_party/         # Vendored libraries: civetweb, rapidyaml
```

## Credits

- Dog silhouette in the logo: "Sitting dog" from [game-icons.net](https://game-icons.net), [CC BY 3.0](https://creativecommons.org/licenses/by/3.0/)
- Icons: [oh-vue-icons](https://oh-vue-icons.js.org)

## License

[MIT](LICENSE)
