<script setup lang="ts">
// Counterpart of render_search_popup in src/ui.cpp (Ctrl+P): find a section by name
import { computed, onBeforeUnmount, onMounted, ref } from 'vue'
import { openSection, state, type Section } from '../store'

const emit = defineEmits<{ close: [] }>()

const search = ref('')
const selected = ref(0)
const input = ref<HTMLInputElement>()

// Escape closes the modal no matter where the focus is
function onKeydown(event: KeyboardEvent) {
  if (event.key !== 'Escape') return
  event.preventDefault()
  event.stopPropagation()
  emit('close')
}

onMounted(() => {
  input.value?.focus()
  window.addEventListener('keydown', onKeydown, true)
})
onBeforeUnmount(() => window.removeEventListener('keydown', onKeydown, true))

const matches = computed<Section[]>(() =>
  state.sections.filter((s: Section) => s.name.toLowerCase().includes(search.value.toLowerCase())),
)

function move(step: number) {
  const count = Math.max(1, matches.value.length)
  selected.value = (selected.value + step + count) % count
}

function pick(section?: Section) {
  if (section) openSection(section)
  emit('close')
}
</script>

<template>
  <!-- Backdrop: dims and blurs everything behind the modal; clicking it closes the modal -->
  <div
    class="fixed inset-0 z-30 flex items-center justify-center bg-black/50 p-4 backdrop-blur-sm"
    @click.self="emit('close')"
  >
    <div
      class="flex max-h-full w-[500px] max-w-full flex-col overflow-hidden rounded-xl border border-border bg-surface shadow-2xl shadow-black/60"
      role="dialog"
      aria-modal="true"
      aria-label="Search Section"
      @keydown.down.prevent="move(1)"
      @keydown.up.prevent="move(-1)"
      @keydown.enter="pick(matches[selected])"
    >
      <div class="flex items-center gap-2.5 py-3 pr-3 pl-4">
        <span class="flex-1 font-semibold">Search Section</span>
        <button class="btn btn-ghost btn-icon text-muted hover:text-text" title="Close (Esc)" aria-label="Close" @click="emit('close')">
          <v-icon name="io-close" />
        </button>
      </div>

      <div class="px-4">
        <label class="field flex items-center gap-2 focus-within:bg-active">
          <v-icon name="bi-search" scale="0.85" class="shrink-0 text-muted" />
          <input
            ref="input"
            v-model="search"
            class="min-w-0 flex-1 bg-transparent py-0.5 outline-none placeholder:text-muted"
            placeholder="Type a section name..."
            @input="selected = 0"
          />
        </label>
      </div>

      <ul class="h-[280px] overflow-y-auto px-4 py-2.5">
        <li v-if="matches.length === 0" class="px-2 py-1.5 text-muted">No sections found</li>
        <li
          v-for="(section, i) in matches"
          :key="section.id"
          class="selectable truncate px-2 py-1.5"
          :class="{ 'selectable-active': i === selected }"
          @click="pick(section)"
        >
          {{ section.name }}
        </li>
      </ul>

      <div class="flex gap-4 border-t border-border bg-bg px-4 py-2.5 text-[0.85em] text-muted">
        <span>↑↓ Navigate</span>
        <span>Enter Open</span>
        <span>Esc Close</span>
      </div>
    </div>
  </div>
</template>
