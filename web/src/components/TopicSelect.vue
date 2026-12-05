<script setup lang="ts">
// Counterpart of the topic combo in src/ui.cpp: a dropdown with a search box, navigable by keyboard
import { computed, nextTick, ref } from 'vue'
import { useWodds } from '../useWodds'

const props = defineProps<{ modelValue: string }>()
const emit = defineEmits<{ 'update:modelValue': [topic: string] }>()

const { topics } = useWodds()
const open = ref(false)
const filter = ref('')
const highlighted = ref(0) // index into `filtered`, moved by the arrow keys or the mouse
const filterInput = ref<HTMLInputElement>()
const list = ref<HTMLElement>()

const filtered = computed(() =>
  topics.value.filter((t) => t.name.toLowerCase().includes(filter.value.toLowerCase())),
)

async function show() {
  open.value = true
  filter.value = ''
  highlighted.value = Math.max(0, topics.value.findIndex((t) => t.name === props.modelValue))
  await nextTick()
  filterInput.value?.focus()
  list.value?.children[highlighted.value]?.scrollIntoView({ block: 'nearest' })
}

async function move(step: number) {
  const count = Math.max(1, filtered.value.length)
  highlighted.value = (highlighted.value + step + count) % count
  await nextTick()
  list.value?.children[highlighted.value]?.scrollIntoView({ block: 'nearest' })
}

function pick(topic?: string) {
  if (topic) emit('update:modelValue', topic)
  open.value = false
}
</script>

<template>
  <div class="relative min-w-60 flex-1">
    <button class="field flex w-full cursor-pointer items-center justify-between gap-2 px-3 py-[9px]" @click="show">
      <span class="truncate">{{ modelValue }}&nbsp;</span>
      <v-icon name="bi-chevron-expand" scale="0.8" class="shrink-0 text-muted" />
    </button>

    <template v-if="open">
      <div class="fixed inset-0 z-10" @click="open = false" />
      <div
        class="absolute top-full right-0 left-0 z-20 mt-1.5 flex max-h-[420px] flex-col overflow-hidden rounded-xl border border-border bg-surface shadow-2xl shadow-black/40"
        @keydown.esc="open = false"
        @keydown.down.prevent="move(1)"
        @keydown.up.prevent="move(-1)"
        @keydown.enter="pick(filtered[highlighted]?.name)"
      >
        <div class="p-2 pb-0">
          <label class="field flex items-center gap-2.5 px-3 focus-within:bg-active">
            <v-icon name="bi-search" scale="0.85" class="shrink-0 text-muted" />
            <input
              ref="filterInput"
              v-model="filter"
              class="min-w-0 flex-1 bg-transparent py-1 outline-none placeholder:text-muted"
              placeholder="Search topics..."
              @input="highlighted = 0"
            />
          </label>
        </div>

        <p class="px-4 pt-2.5 pb-1 text-[0.85em] text-muted">Topics</p>
        <ul ref="list" class="min-h-0 flex-1 overflow-y-auto px-2 pb-2">
          <li
            v-for="(topic, i) in filtered"
            :key="topic.name"
            class="flex cursor-pointer items-center gap-2.5 rounded-frame border px-3 py-[7px] select-none"
            :class="i === highlighted ? 'border-border bg-hover' : 'border-transparent'"
            @mousemove="highlighted = i"
            @click="pick(topic.name)"
          >
            <v-icon name="bi-arrow-right" scale="0.8" class="shrink-0 text-muted" />
            <span class="min-w-0 flex-1 truncate">{{ topic.name }}</span>
            <v-icon v-if="topic.name === modelValue" name="bi-check" class="shrink-0" />
          </li>
          <li v-if="filtered.length === 0" class="px-3 py-[7px] text-muted">No topics found</li>
        </ul>

        <div class="flex items-center gap-2 border-t border-border bg-bg px-3 py-2 text-[0.85em] text-muted">
          <span class="flex size-5 items-center justify-center rounded-[3px] border border-border bg-field">
            <v-icon name="bi-arrow-return-left" scale="0.7" />
          </span>
          Select topic
        </div>
      </div>
    </template>
  </div>
</template>
