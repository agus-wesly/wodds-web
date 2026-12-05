<script setup lang="ts">
// Counterpart of StatusPill in src/ui.cpp: colored text on a background of the same color (15% alpha)
defineProps<{ color: 'success' | 'info' | 'muted' | 'danger' }>()

const classes = {
  success: 'bg-success/15 text-success',
  info: 'bg-info/15 text-info',
  muted: 'bg-muted/15 text-muted',
  danger: 'bg-danger/15 text-danger-hover',
}
</script>

<template>
  <span class="rounded-full px-2 py-0.5 whitespace-nowrap" :class="classes[color]"><slot /></span>
</template>
