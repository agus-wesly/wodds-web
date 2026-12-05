<script setup lang="ts">
import { computed } from 'vue'
import { flattenJson, RawNumber } from '../json'
import { clearMonitor, monitorOf, runtime, showToast, state, type Section } from '../store'
import JsonEditor from './JsonEditor.vue'

const props = defineProps<{ section: Section }>()

const monitor = computed(() => monitorOf(props.section))
const locked = computed(() => !!runtime.locked[props.section.id])

// Shown newest first
const history = computed(() => [...monitor.value.items].reverse())
const selectedEntry = computed(() => history.value[monitor.value.selected])
const rows = computed(() => (selectedEntry.value ? flattenJson(selectedEntry.value.value) : []))

// JSON mode: the selected sample as indented JSON. JSON.rawJSON writes numbers back with their original text.
const jsonText = computed(() => {
  if (!selectedEntry.value) return ''
  const replacer = (_key: string, value: unknown) =>
    value instanceof RawNumber ? (JSON as any).rawJSON(value.text) : value
  return JSON.stringify(selectedEntry.value.value, replacer, 4)
})

// "20:55:44" and "280" (milliseconds); the list renders them small, with the milliseconds dimmed
function formatTime(timestamp: number) {
  const d = new Date(timestamp)
  const pad = (n: number, width = 2) => String(n).padStart(width, '0')
  return {
    time: `${pad(d.getHours())}:${pad(d.getMinutes())}:${pad(d.getSeconds())}`,
    ms: pad(d.getMilliseconds(), 3),
  }
}

// Copies the JSON view to the clipboard
async function copyJson() {
  try {
    await navigator.clipboard.writeText(jsonText.value)
  } catch {
    // navigator.clipboard only works on https / localhost, so fall back to a hidden textarea
    const area = document.createElement('textarea')
    area.value = jsonText.value
    area.style.position = 'fixed'
    area.style.opacity = '0'
    document.body.appendChild(area)
    area.select()
    const copied = document.execCommand('copy')
    area.remove()
    if (!copied) return showToast('Copy failed', 3)
  }
  showToast('JSON copied to clipboard')
}
</script>

<template>
  <div class="flex h-full flex-col overflow-hidden rounded-window border border-border">
    <div class="flex h-10 shrink-0 items-center gap-0.5 border-b border-border pr-1.5 pl-3">
      <span class="flex-1 text-muted">Monitor</span>
      <button
        class="btn btn-ghost btn-icon"
        :class="{ 'bg-hover text-danger-hover': locked }"
        :title="locked ? 'Unlock monitor (show incoming data again)' : 'Lock monitor (ignore incoming data)'"
        :aria-label="locked ? 'Unlock monitor' : 'Lock monitor'"
        :aria-pressed="locked"
        @click="runtime.locked[section.id] = !locked"
      >
        <v-icon :name="locked ? 'bi-lock' : 'bi-unlock'" scale="0.9" />
      </button>
      <button class="btn btn-ghost btn-icon mr-2" title="Clear monitor" aria-label="Clear monitor" @click="clearMonitor(section)">
        <v-icon name="gi-broom" scale="0.9" />
      </button>
      <!-- View mode: a two-segment switch, the active segment is raised -->
      <div class="flex gap-0.5 rounded-frame border border-border bg-surface p-0.5" role="group" aria-label="View mode">
        <button
          v-for="mode in ['table', 'json'] as const"
          :key="mode"
          class="flex h-6 w-8 cursor-pointer items-center justify-center rounded-[3px] border"
          :class="
            state.layout.monitorMode === mode
              ? 'border-border bg-active text-text'
              : 'border-transparent text-muted hover:text-text'
          "
          :title="mode === 'table' ? 'Table view' : 'JSON view'"
          :aria-label="mode === 'table' ? 'Table view' : 'JSON view'"
          :aria-pressed="state.layout.monitorMode === mode"
          @click="state.layout.monitorMode = mode"
        >
          <v-icon :name="mode === 'table' ? 'bi-table' : 'bi-braces'" scale="0.85" />
        </button>
      </div>
    </div>

    <!-- Empty state: shown until the first sample arrives -->
    <div v-if="history.length === 0" class="flex min-h-0 flex-1 flex-col items-center justify-center gap-4 p-4 text-center">
      <v-icon name="gi-sitting-dog" scale="6" class="text-active" />
      <p>No data received yet</p>
      <p class="text-[0.9em] text-muted">{{ locked ? 'Monitor is locked, unlock it to see incoming data' : 'Waiting for data...' }}</p>
    </div>

    <div v-else class="flex min-h-0 flex-1 font-mono text-[0.95em]">
      <!-- History -->
      <ul class="shrink-0 overflow-y-auto border-r border-border p-1.5">
        <li
          v-for="(entry, k) in history"
          :key="k"
          class="selectable px-1.5 py-1 text-[0.85em] whitespace-nowrap"
          :class="{ 'selectable-active': monitor.selected === k }"
          @click="monitor.selected = k"
        >
          {{ formatTime(entry.timestamp).time }}<span class="text-muted">.{{ formatTime(entry.timestamp).ms }}</span>
        </li>
      </ul>

      <!-- Table -->
      <!-- JSON view: the same editor as the Publisher, read-only -->
      <div v-if="state.layout.monitorMode === 'json'" class="relative min-w-0 flex-1">
        <JsonEditor :model-value="jsonText" readonly class="h-full text-[1.05em]" />
        <button
          class="btn btn-icon absolute top-1.5 right-3.5 bg-surface"
          title="Copy JSON to clipboard"
          aria-label="Copy JSON to clipboard"
          @click="copyJson"
        >
          <v-icon name="bi-clipboard" scale="0.85" />
        </button>
      </div>

      <div v-else class="min-w-0 flex-1 overflow-y-auto">
        <table class="w-full table-fixed border-collapse">
          <thead class="sticky top-0 bg-surface text-left">
            <tr>
              <th class="w-[30%] border-r border-b border-border px-3 py-[7px] font-normal">Name</th>
              <th class="w-[84px] border-r border-b border-border px-3 py-[7px] font-normal">Type</th>
              <th class="border-b border-border px-3 py-[7px] font-normal">Value</th>
            </tr>
          </thead>
          <tbody>
            <tr v-for="row in rows" :key="row.name" class="even:bg-text/3">
              <td class="truncate border-r border-b border-border px-3 py-[7px]">{{ row.name }}</td>
              <td class="truncate border-r border-b border-border px-3 py-[7px] text-muted">{{ row.type }}</td>
              <td class="border-b border-border px-3 py-[7px] break-all">{{ row.value }}</td>
            </tr>
          </tbody>
        </table>
      </div>
    </div>
  </div>
</template>
