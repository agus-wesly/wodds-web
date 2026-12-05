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

Several people can use it at the same time. Each browser tab is its own session with its own sections, and all sessions share one DDS participant. Every section gets its own DataReader, so what one person monitors never affects anyone else.

![WODDS Web in dark mode, publishing at 1 Hz](docs/preview-dark.png)

## Features

- **Publish** a JSON sample continuously at up to 100 Hz; the editor locks while a section is publishing
- **Monitor in real time**: every section subscribes to its topic as soon as it exists, and samples are pushed to the browser the moment OpenDDS delivers them
- **Lock / unlock** a Monitor to freeze what is on screen, and view samples as a table or as read-only JSON with one-click copy
- **Sections** keep a topic, its JSON and its frequency together; save one to a file and load it elsewhere
- **Import** a `.json` file straight into the editor, or generate the default JSON of a topic
- **QoS at a glance**: reliability, durability and liveliness of the selected topic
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

## Add your topics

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

## Keyboard shortcuts

| Shortcut | Action |
| --- | --- |
| `Ctrl` + `Enter` | Send once |
| `Ctrl` + `Shift` + `Enter` | Start / stop publish |
| `Ctrl` + `P` | Search section |
| `Ctrl` + `B` | Show / hide sidebar |

## Develop

With `wodds-server` running on port 6968, start the UI with hot reload:

```bash
cd web && npm run dev
```

```
.
├── idl/                 # IDL type definitions (one topic per file)
├── topics.yaml          # Topics to create + their QoS
├── rtps.ini             # OpenDDS domain participant / transport config
├── generate.py          # Generates src/generated.hpp from idl/
├── src/
│   ├── server.cpp       # HTTP + WebSocket server, sessions, publish, one DataReader + listener per section
│   ├── core.hpp         # Topic loading (one writer per topic, readers are created on demand)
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
