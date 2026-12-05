// Application state. Sections live in the browser (localStorage); the server only knows about running jobs.
import { computed, markRaw, reactive, watch } from 'vue'
import { formatJson, parseSamples } from './json'
import { BrowserToServerMessageType, ServerToBrowserMessageType, type TopicInfo } from './protocol'
import { automatic, useWodds } from './useWodds'

export interface Section {
  id: number
  name: string
  topic: string
  json: string
  freqs: number // Hz
}

export interface MonitorEntry {
  timestamp: number // milliseconds since epoch
  value: unknown // one sample
}

export interface Monitor {
  items: MonitorEntry[] // ordered oldest to newest, at most MAX_MONITOR_ITEM
  selected: number // index counted from the newest (0 = newest)
}

const STORAGE_KEY = 'wodds-state'
const MAX_MONITOR_ITEM = 200

const { topics, send, onMessage } = useWodds()

// ---------------------------------------------------------------------------
// Persisted state (replaces state.json)
// ---------------------------------------------------------------------------
function loadState() {
  const defaults = {
    sections: [] as Section[],
    activeId: -1,
    latestId: 0,
    layout: { sidebarWidth: 260, requestRatio: 0.5, showSidebar: true, showPublisher: true, showMonitor: true, monitorMode: 'table' as 'table' | 'json', theme: 'dark' as 'dark' | 'light' },
  }
  try {
    const saved = JSON.parse(localStorage.getItem(STORAGE_KEY) ?? '{}')
    // The automatic page only borrows the layout: its sections come from the server
    if (automatic) return { ...defaults, layout: { ...defaults.layout, ...saved.layout } }
    return { ...defaults, ...saved, layout: { ...defaults.layout, ...saved.layout } }
  } catch {
    return defaults
  }
}

export const state = reactive(loadState())
if (!automatic) watch(state, () => localStorage.setItem(STORAGE_KEY, JSON.stringify(state)), { deep: true })

watch(() => state.layout.theme, (theme) => (document.documentElement.dataset.theme = theme), { immediate: true })

// ---------------------------------------------------------------------------
// Transient state (lost when the tab closes, just like the session on the server)
// ---------------------------------------------------------------------------
export const runtime = reactive({
  publishing: {} as Record<number, boolean>,
  locked: {} as Record<number, boolean>, // a locked Monitor ignores incoming samples
  monitors: {} as Record<number, Monitor>,
  tabs: [] as number[], // automatic page: ids of the sections with an open tab, each one listens to its topic
  toast: { message: '', visible: false },
  searchOpen: false, // the Search Section modal (Ctrl+P or the sidebar button)
})

export const activeSection = computed(() => state.sections.find((s: Section) => s.id === state.activeId))

export function topicOf(section: Section): TopicInfo | undefined {
  return topics.value.find((t) => t.name === section.topic)
}

export function monitorOf(section: Section): Monitor {
  // Read it back from runtime so the reactive object is returned, not the raw one
  if (!runtime.monitors[section.id]) runtime.monitors[section.id] = { items: [], selected: 0 }
  return runtime.monitors[section.id]
}

let toastTimer = 0
export function showToast(message: string, seconds = 2) {
  runtime.toast = { message, visible: true }
  clearTimeout(toastTimer)
  toastTimer = window.setTimeout(() => (runtime.toast.visible = false), seconds * 1000)
}

// ---------------------------------------------------------------------------
// Section
// ---------------------------------------------------------------------------
// The content of a saved section file: a Section without its id (ids are per browser)
export type SavedSection = Omit<Section, 'id'>

// Without an argument a blank section is created; with one, the section comes from a saved file
export function addSection(saved?: SavedSection) {
  const section: Section = {
    id: state.latestId++,
    name: saved?.name ?? 'New Section',
    topic: topics.value[0]?.name ?? '',
    json: saved?.json ?? '{\n\t\n}',
    freqs: Math.min(Math.max(saved?.freqs ?? 1.0, 0), 100),
  }
  // Keep the saved topic only if this server knows it (or the topic list has not arrived yet)
  if (saved && (topics.value.length === 0 || topics.value.some((t) => t.name === saved.topic))) section.topic = saved.topic
  state.sections.push(section)
  state.activeId = section.id
  listen(section)
}

// Automatic page: a click on a section opens its tab and starts listening.
// The tab stands for the reader and the writer of its topic: closing it stops listening and publishing.
export function openSection(section: Section) {
  if (automatic && !runtime.tabs.includes(section.id)) {
    runtime.tabs.push(section.id)
    listen(section)
  }
  state.activeId = section.id
}

export function closeTab(section: Section) {
  const index = runtime.tabs.indexOf(section.id)
  if (index < 0) return
  send({ type: BrowserToServerMessageType.StopPublish, section_id: section.id })
  send({ type: BrowserToServerMessageType.Unlisten, section_id: section.id })
  delete runtime.locked[section.id]
  delete runtime.monitors[section.id]
  runtime.tabs.splice(index, 1)
  if (state.activeId === section.id) state.activeId = runtime.tabs[Math.min(index, runtime.tabs.length - 1)] ?? -1
}

// Starts over with a new reader and an empty Monitor
export function reloadTab(section: Section) {
  send({ type: BrowserToServerMessageType.Unlisten, section_id: section.id })
  clearMonitor(section)
  listen(section)
}

export function deleteSection(section: Section) {
  closeTab(section)
  send({ type: BrowserToServerMessageType.StopPublish, section_id: section.id })
  send({ type: BrowserToServerMessageType.Unlisten, section_id: section.id })
  delete runtime.publishing[section.id]
  delete runtime.locked[section.id]
  delete runtime.monitors[section.id]

  const index = state.sections.indexOf(section)
  state.sections.splice(index, 1)
  if (state.activeId === section.id)
    state.activeId = state.sections[Math.min(index, state.sections.length - 1)]?.id ?? -1
}

export function selectTopic(section: Section, topic: string) {
  section.topic = topic
  section.name = topic
  listen(section)
}

// Automatic page: the server forgets every topic and discovers them again, so the topics of an
// application that crashed disappear. The sections come back through the Topics messages.
export function refreshTopics() {
  send({ type: BrowserToServerMessageType.Refresh, section_id: -1 })
}

// ---------------------------------------------------------------------------
// Publisher
// ---------------------------------------------------------------------------
export function sendOnce(section: Section) {
  if (!topicOf(section)) return
  send({ type: BrowserToServerMessageType.Publish, section_id: section.id, topic: section.topic, json: section.json })
}

// The running/stopped status comes from the server via the PublishState message
export function togglePublish(section: Section) {
  if (runtime.publishing[section.id]) {
    send({ type: BrowserToServerMessageType.StopPublish, section_id: section.id })
  } else if (topicOf(section)) {
    send({
      type: BrowserToServerMessageType.StartPublish,
      section_id: section.id,
      topic: section.topic,
      json: section.json,
      hz: section.freqs,
    })
  }
}

// ---------------------------------------------------------------------------
// Monitor
// ---------------------------------------------------------------------------
function listen(section: Section) {
  if (topicOf(section)) send({ type: BrowserToServerMessageType.Listen, section_id: section.id, topic: section.topic })
}

export function clearMonitor(section: Section) {
  runtime.monitors[section.id] = { items: [], selected: 0 }
}

// ---------------------------------------------------------------------------
// Messages from the server
// ---------------------------------------------------------------------------
let automaticSessionId = -1 // session of the last Topics message on the automatic page

onMessage((message) => {
  switch (message.type) {
    case ServerToBrowserMessageType.Topics:
      if (automatic) {
        // Sent on connect, whenever a topic is discovered, and empty after a refresh: one section per topic.
        // Nothing listens until the section is opened (see openSection).
        const reconnected = message.session_id !== automaticSessionId
        automaticSessionId = message.session_id
        if (reconnected) runtime.publishing = {} // a new session has no running jobs
        // After a refresh (from any tab) or a server restart the server does not know these topics anymore
        for (const section of state.sections.filter((s: Section) => !topicOf(s))) deleteSection(section)
        for (const topic of message.topics) {
          const section = state.sections.find((s: Section) => s.topic === topic.name)
          if (!section) state.sections.push({ id: state.latestId++, name: topic.name, topic: topic.name, json: formatJson(topic.default_json) ?? topic.default_json, freqs: 1.0 })
          else if (reconnected && runtime.tabs.includes(section.id)) listen(section) // the new session lost the readers
        }
        break
      }
      runtime.publishing = {}
      for (const section of state.sections) {
        if (!topicOf(section)) section.topic = message.topics[0]?.name ?? ''
        listen(section)
      }
      break

    case ServerToBrowserMessageType.PublishState:
      runtime.publishing[message.section_id] = message.running
      break

    case ServerToBrowserMessageType.Sample: {
      const section = state.sections.find((s: Section) => s.id === message.section_id)
      if (!section || runtime.locked[section.id]) break
      const monitor = monitorOf(section)
      for (const value of parseSamples(message.samples)) {
        monitor.items.push(markRaw({ timestamp: message.timestamp, value }))
        if (monitor.items.length > MAX_MONITOR_ITEM) monitor.items.shift()
        if (monitor.selected > 0) monitor.selected++ // the selection keeps pointing at the same sample
      }
      monitor.selected = Math.min(monitor.selected, Math.max(0, monitor.items.length - 1))
      break
    }

    case ServerToBrowserMessageType.Error:
      showToast(message.message, 3)
      break
  }
})
