<script setup lang="ts">
// Counterpart of VSplitter in src/ui.cpp: a thin line that can be dragged left and right
import { ref } from 'vue'

// quiet: the line stays invisible until hovered or dragged (used between bordered panes)
defineProps<{ quiet?: boolean }>()
const emit = defineEmits<{ drag: [dx: number] }>()
const dragging = ref(false)

function onPointerDown(event: PointerEvent) {
  dragging.value = true
  ;(event.currentTarget as HTMLElement).setPointerCapture(event.pointerId)
}
</script>

<template>
  <div
    class="group flex w-2.5 shrink-0 cursor-ew-resize justify-center"
    @pointerdown="onPointerDown"
    @pointermove="dragging && emit('drag', $event.movementX)"
    @pointerup="dragging = false"
  >
    <div :class="dragging ? 'w-0.5 bg-accent' : [quiet ? 'bg-transparent' : 'bg-border', 'w-px group-hover:w-0.5 group-hover:bg-accent']" />
  </div>
</template>
