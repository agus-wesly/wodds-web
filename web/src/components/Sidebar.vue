<script setup lang="ts">
import { nextTick, ref } from 'vue'
import { addSection, deleteSection, openSection, refreshTopics, runtime, showToast, state, topicOf, type SavedSection, type Section } from '../store'
import { automatic } from '../useWodds'

// Rename
const renamingId = ref(-1)
const renameBuffer = ref('')
const renameInput = ref<HTMLInputElement[]>([])

async function startRename(section: Section) {
  renamingId.value = section.id
  renameBuffer.value = section.name
  await nextTick()
  renameInput.value[0]?.select()
}

function commitRename(section: Section) {
  if (renameBuffer.value) section.name = renameBuffer.value
  renamingId.value = -1
}

// Right-click menu
const menu = ref<{ section: Section; x: number; y: number } | null>(null)

function openMenu(event: MouseEvent, section: Section) {
  menu.value = { section, x: event.clientX, y: event.clientY }
}

// Save: write the section to a .json file the user picks
async function saveSection(section: Section) {
  const saved: SavedSection = { name: section.name, topic: section.topic, json: section.json, freqs: section.freqs }
  const text = JSON.stringify(saved, null, 4)
  const filename = section.name.replace(/[\\/:*?"<>|]/g, '_') + '.json'

  // showSaveFilePicker lets the user choose the location, but only exists in Chromium on https / localhost
  const showSaveFilePicker = (window as any).showSaveFilePicker
  if (showSaveFilePicker) {
    try {
      const handle = await showSaveFilePicker({
        suggestedName: filename,
        types: [{ description: 'WODDS section', accept: { 'application/json': ['.json'] } }],
      })
      const writable = await handle.createWritable()
      await writable.write(text)
      await writable.close()
      showToast(`Saved ${handle.name}`)
    } catch (error) {
      if ((error as DOMException).name !== 'AbortError') showToast('Save failed', 3) // AbortError = user cancelled
    }
    return
  }

  // Otherwise fall back to a normal download; the browser decides where it goes
  const url = URL.createObjectURL(new Blob([text], { type: 'application/json' }))
  const link = document.createElement('a')
  link.href = url
  link.download = filename
  link.click()
  URL.revokeObjectURL(url)
}

// "+" menu: new blank section, or a section loaded from a saved file
// Holds the menu position while open. It is positioned with `fixed` so a narrow sidebar cannot clip it.
const addMenu = ref<{ x: number; y: number } | null>(null)

function toggleAddMenu(event: MouseEvent) {
  const rect = (event.currentTarget as HTMLElement).getBoundingClientRect()
  addMenu.value = addMenu.value ? null : { x: rect.left, y: rect.bottom + 4 }
}
const fileInput = ref<HTMLInputElement>()

async function loadSection(event: Event) {
  const input = event.target as HTMLInputElement
  const file = input.files?.[0]
  input.value = '' // so picking the same file again still fires "change"
  if (!file) return

  let saved: SavedSection
  try {
    saved = JSON.parse(await file.text())
  } catch {
    return showToast(`Load failed: ${file.name} is not valid JSON`, 3)
  }
  if (
    typeof saved?.name !== 'string' || typeof saved.topic !== 'string' ||
    typeof saved.json !== 'string' || typeof saved.freqs !== 'number'
  )
    return showToast(`Load failed: ${file.name} is not a saved section`, 3)

  addSection(saved)
  showToast(`Loaded ${file.name}`)
}
</script>

<template>
  <div class="mb-2 flex h-8 items-center gap-0.5 pl-1">
    <span class="flex min-w-0 flex-1 items-center gap-2 font-semibold">
      <img src="/logo.svg" alt="" class="size-7 shrink-0" />
      <span class="truncate">WODDS</span>
    </span>
    <!-- On the automatic page the sections are created from the discovered topics -->
    <button v-if="automatic" class="btn btn-ghost btn-icon" title="Refresh topics (discover again)" aria-label="Refresh topics" @click="refreshTopics">
      <v-icon name="bi-arrow-clockwise" scale="0.85" />
    </button>
    <button v-else class="btn btn-ghost btn-icon" :class="{ 'bg-hover': addMenu }" title="Add section" aria-label="Add section" @click="toggleAddMenu">
      <v-icon name="bi-plus-lg" scale="0.85" />
    </button>
    <button class="btn btn-ghost btn-icon" title="Search section (Ctrl+P)" aria-label="Search section" @click="runtime.searchOpen = true">
      <v-icon name="bi-search" scale="0.85" />
    </button>
    <input ref="fileInput" type="file" accept=".json,application/json" class="hidden" @change="loadSection" />
    <template v-if="addMenu">
      <div class="fixed inset-0 z-10" @click="addMenu = null" @contextmenu.prevent="addMenu = null" />
      <ul
        class="fixed z-20 rounded-window border border-border bg-surface p-1.5 whitespace-nowrap"
        :style="{ left: addMenu.x + 'px', top: addMenu.y + 'px' }"
      >
        <li class="selectable px-2.5 py-1.5" @click="addSection(), (addMenu = null)">New section</li>
        <li class="selectable px-2.5 py-1.5" @click="fileInput?.click(), (addMenu = null)">Add section from file...</li>
      </ul>
    </template>
  </div>

  <ul class="flex flex-col gap-0.5">
    <li v-for="section in state.sections" :key="section.id">
      <input
        v-if="renamingId === section.id"
        ref="renameInput"
        v-model="renameBuffer"
        class="field w-full"
        @keydown.enter="commitRename(section)"
        @keydown.esc="renamingId = -1"
        @blur="renamingId = -1"
      />
      <div
        v-else
        class="selectable flex h-8 items-center"
        :class="section.id === state.activeId ? 'selectable-active text-text' : 'text-muted'"
        @click="openSection(section)"
        @contextmenu.prevent="openMenu($event, section)"
      >
        <span
          class="mx-1.5 size-[7px] shrink-0 rounded-full"
          :class="runtime.publishing[section.id] ? 'bg-success' : 'bg-active'"
        />
        <span class="truncate pr-1.5 pl-1">{{ section.name }}</span>
        <span v-if="(topicOf(section)?.type_variants ?? 1) > 1" class="ml-auto pr-2 font-semibold text-danger-hover" title="Type conflict: this topic is used with different type structures">!</span>
      </div>
    </li>
  </ul>
  <p v-if="state.sections.length === 0" class="mt-2 pl-1.5 text-muted">{{ automatic ? 'No topics discovered yet.' : 'No sections yet.' }}</p>

  <template v-if="menu">
    <div class="fixed inset-0 z-10" @click="menu = null" @contextmenu.prevent="menu = null" />
    <ul
      class="fixed z-20 min-w-28 rounded-window border border-border bg-surface p-1.5"
      :style="{ left: menu.x + 'px', top: menu.y + 'px' }"
    >
      <li class="selectable px-2.5 py-1.5" @click="startRename(menu.section), (menu = null)">Rename</li>
      <li class="selectable px-2.5 py-1.5" @click="saveSection(menu.section), (menu = null)">Save section...</li>
      <li v-if="!automatic" class="selectable px-2.5 py-1.5" @click="deleteSection(menu.section), (menu = null)">Delete</li>
    </ul>
  </template>
</template>
