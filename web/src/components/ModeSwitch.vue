<script setup lang="ts">
// Switch between the automatic page (/) and the manual page (/manual).
// A plain link: the mode is decided from the URL when the page loads.
import { automatic } from '../useWodds'
</script>

<template>
  <a
    :href="automatic ? '/manual' : '/'"
    role="switch"
    :aria-checked="automatic"
    :title="automatic ? 'Switch to manual topics' : 'Switch to automatic discovery'"
    class="flex h-8 shrink-0 items-center gap-2 px-1"
  >
    <span class="flex h-[18px] w-8 items-center rounded-full p-0.5 transition-colors" :class="automatic ? 'bg-accent' : 'bg-active'">
      <span class="size-3.5 rounded-full bg-white transition-transform" :class="{ 'translate-x-3.5': automatic }" />
    </span>
    <span :class="automatic ? 'text-text' : 'text-muted'">Automatic</span>
  </a>
</template>
