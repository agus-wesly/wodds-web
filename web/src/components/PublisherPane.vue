<script setup lang="ts">
import { ref } from 'vue'
import { formatJson } from '../json'
import { runtime, showToast, togglePublish, topicOf, type Section } from '../store'
import JsonEditor from './JsonEditor.vue'

const props = defineProps<{ section: Section }>()

function format() {
  const formatted = formatJson(props.section.json)
  if (formatted === null) showToast('Format failed: invalid JSON', 3)
  else props.section.json = formatted
}

function generate() {
  const json = topicOf(props.section)?.default_json
  if (json) props.section.json = formatJson(json) ?? json
}

// Import: load a .json file picked by the user into the editor
const fileInput = ref<HTMLInputElement>()
const MAX_IMPORT_BYTES = 5 * 1024 * 1024

async function importFile(event: Event) {
  const input = event.target as HTMLInputElement
  const file = input.files?.[0]
  input.value = '' // so picking the same file again still fires "change"
  if (!file) return
  if (file.size > MAX_IMPORT_BYTES) return showToast('Import failed: file is larger than 5 MB', 3)

  const formatted = formatJson(await file.text())
  if (formatted === null) return showToast(`Import failed: ${file.name} is not valid JSON`, 3)
  props.section.json = formatted
  showToast(`Imported ${file.name}`)
}

function setFrequency(event: Event) {
  const value = parseFloat((event.target as HTMLInputElement).value) || 0
  props.section.freqs = Math.min(Math.max(value, 0), 100)
}
</script>

<template>
  <div class="@container flex h-full flex-col overflow-hidden rounded-window border border-border">
    <!-- Header: title on the left; editor actions, frequency and publish together on the right -->
    <div class="flex h-10 shrink-0 items-center gap-2 border-b border-border pr-1 pl-3">
      <span class="min-w-0 flex-1 truncate text-muted @max-xs:invisible">Publisher</span>

      <div class="flex shrink-0 items-center gap-0.5">
        <input ref="fileInput" type="file" accept=".json,application/json" class="hidden" @change="importFile" />
        <button class="btn btn-ghost btn-icon" title="Import JSON file" aria-label="Import JSON file" :disabled="runtime.publishing[section.id]" @click="fileInput?.click()">
          <v-icon name="co-cloud-upload" />
        </button>
        <button class="btn btn-ghost btn-icon" title="Format JSON" aria-label="Format JSON" :disabled="runtime.publishing[section.id]" @click="format">
          <v-icon name="bi-magic" scale="0.9" />
        </button>
        <button class="btn btn-ghost btn-icon" title="Generate default JSON" aria-label="Generate default JSON" :disabled="runtime.publishing[section.id]" @click="generate">
          <v-icon name="gi-star-cycle" scale="0.9" />
        </button>
      </div>

      <div class="flex shrink-0 items-center gap-0.5">
        <!-- Frequency: one box holding the value and its unit, right next to the publish button -->
        <label class="mr-1 flex items-center gap-1.5 rounded-frame px-2.5 hover:bg-hover focus-within:bg-hover" title="Publish frequency (0 - 100 Hz)">
          <span class="hidden text-[0.85em] text-muted @md:inline">Frequency</span>
          <input
            class="w-11 bg-transparent py-[7px] text-right font-mono leading-none outline-none"
            inputmode="decimal"
            aria-label="Publish frequency in Hz"
            :value="section.freqs.toFixed(1)"
            @focus="($event.target as HTMLInputElement).select()"
            @change="setFrequency"
            @keydown.enter="($event.target as HTMLInputElement).blur()"
          />
          <span class="text-[0.85em] text-muted">Hz</span>
        </label>
        <!-- The dog sits while idle and runs while publishing -->
        <button
          class="btn btn-ghost btn-icon text-accent"
          :title="runtime.publishing[section.id] ? 'Stop Publish' : 'Start Publish'"
          :aria-label="runtime.publishing[section.id] ? 'Stop Publish' : 'Start Publish'"
          :aria-pressed="!!runtime.publishing[section.id]"
          @click="togglePublish(section)"
        >
          <svg
            v-if="runtime.publishing[section.id]"
            class="size-[22px]"
            viewBox="0 0 24 24"
            fill="currentColor"
            stroke="currentColor"
            stroke-linecap="round"
            stroke-linejoin="round"
          >
            <g class="dog-run">
              <!-- Body + head -->
              <path
                stroke-width="1.2"
                d="M5.6 8.6h9.6l1-3.9 1-2.3 1.4 2.4 3.3.9.6 1.4-2.7 1.3-1.3 3.4c-.5 1.2-1.5 1.9-2.8 1.9H7.4c-1.3 0-2.4-1-2.4-2.4 0-.9.2-2.1.6-2.7z"
              />
              <!-- Tail -->
              <path fill="none" stroke-width="1.7" d="M5.4 9.6C3.6 9.4 2.4 8.4 1.6 6.6" />
              <!-- Legs: each one swings around its top end -->
              <g fill="none" stroke-width="1.9">
                <path class="dog-leg dog-front" d="M15.3 12.2v6.6" />
                <path class="dog-leg dog-front dog-late" d="M16.6 12.2v6.6" />
                <path class="dog-leg dog-hind" d="M6.4 12.2v6.6" />
                <path class="dog-leg dog-hind dog-late" d="M7.7 12.2v6.6" />
              </g>
            </g>
          </svg>
          <v-icon v-else name="gi-sitting-dog" scale="1.05" />
        </button>
      </div>
    </div>

    <!-- key: one editor per section, so undo histories do not mix.
         Locked while publishing: the server keeps sending the JSON it got at Start Publish, so edits would not apply. -->
    <JsonEditor
      :key="section.id"
      v-model="section.json"
      :readonly="!!runtime.publishing[section.id]"
      class="flex-1"
      :class="{ 'opacity-60': runtime.publishing[section.id] }"
      :title="runtime.publishing[section.id] ? 'Stop publishing to edit the JSON' : undefined"
    />
  </div>
</template>

<style scoped>
/* Running dog: a gallop made of three transform-only animations (body bob, front legs, hind legs).
   It only exists in the DOM while publishing, so nothing animates while idle. */
.dog-run {
  transform-origin: 12px 11px;
  animation: dog-bob 0.22s ease-in-out infinite alternate;
}
.dog-leg {
  transform-box: fill-box;
  transform-origin: 50% 0;
  /* Longhands on purpose: the build minifier turns a name-less `animation` shorthand into
     `animation: none`, which drops the duration and freezes the legs. */
  animation-duration: 0.22s;
  animation-timing-function: ease-in-out;
  animation-iteration-count: infinite;
  animation-direction: alternate;
}
.dog-front {
  animation-name: dog-front;
}
.dog-hind {
  animation-name: dog-hind;
}
/* The second leg of each pair trails slightly behind the first */
.dog-late {
  animation-delay: -0.05s;
}

/* from = stretched out in the air, to = legs gathered under the body */
@keyframes dog-bob {
  from { transform: translateY(-0.7px) rotate(-4deg); }
  to { transform: translateY(0.5px) rotate(4deg); }
}
@keyframes dog-front {
  from { transform: rotate(-58deg); }
  to { transform: rotate(34deg); }
}
@keyframes dog-hind {
  from { transform: rotate(58deg); }
  to { transform: rotate(-34deg); }
}

@media (prefers-reduced-motion: reduce) {
  .dog-run,
  .dog-leg {
    animation: none;
  }
}
</style>
