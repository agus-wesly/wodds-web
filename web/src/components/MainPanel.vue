<script setup lang="ts">
import { computed, ref } from 'vue'
import { closeTab, openSection, reloadTab, runtime, selectTopic, state, topicOf, type Section } from '../store'
import { automatic } from '../useWodds'
import ModeSwitch from './ModeSwitch.vue'
import MonitorPane from './MonitorPane.vue'
import PublisherPane from './PublisherPane.vue'
import StatusPill from './StatusPill.vue'
import TopicSelect from './TopicSelect.vue'
import VSplitter from './VSplitter.vue'

const props = defineProps<{ section: Section }>()

const topic = computed(() => topicOf(props.section))
const qos = computed(() => topic.value?.qos)
const tabs = computed(() => state.sections.filter((s: Section) => runtime.tabs.includes(s.id)))

// Right-click menu of a tab
const menu = ref<{ x: number; y: number; tab: Section } | null>(null)

function closeTabs(except?: Section) {
  for (const tab of tabs.value) if (tab !== except) closeTab(tab)
  menu.value = null
}

// Splitter between the JSON panel and the Monitor
const panes = ref<HTMLElement>()
const MIN_PANE = 280 // wide enough for the Publisher header (actions + frequency + publish)

function resizePanes(dx: number) {
  const total = panes.value!.clientWidth
  const left = Math.min(Math.max(total * state.layout.requestRatio + dx, MIN_PANE), total - MIN_PANE)
  state.layout.requestRatio = left / total
}

function togglePane(pane: 'showPublisher' | 'showMonitor') {
  state.layout[pane] = !state.layout[pane]
}
</script>

<template>
  <div class="flex h-full flex-col gap-3">
    <!-- Header: sidebar toggle + section name + status + pane toggles -->
    <div class="flex h-8 items-center gap-2.5">
      <button
        class="btn btn-ghost btn-icon text-muted hover:text-text"
        :title="state.layout.showSidebar ? 'Hide sidebar (Ctrl+B)' : 'Show sidebar (Ctrl+B)'"
        :aria-pressed="state.layout.showSidebar"
        @click="state.layout.showSidebar = !state.layout.showSidebar"
      >
        <v-icon :name="state.layout.showSidebar ? 'bi-box-arrow-left' : 'bi-box-arrow-right'" scale="0.9" />
      </button>
      <span class="truncate text-[1.15em] font-semibold">{{ section.name }}</span>
      <StatusPill v-if="runtime.publishing[section.id]" color="success">
        Publishing · {{ section.freqs.toFixed(1) }} Hz
      </StatusPill>
      <StatusPill v-else color="muted">Idle</StatusPill>

      <!-- Theme switch + pane toggles -->
      <div class="ml-auto flex gap-1">
        <ModeSwitch class="mr-2" />
        <button
          class="btn btn-ghost btn-icon mr-2"
          :title="state.layout.theme === 'dark' ? 'Switch to light mode' : 'Switch to dark mode'"
          :aria-label="state.layout.theme === 'dark' ? 'Switch to light mode' : 'Switch to dark mode'"
          @click="state.layout.theme = state.layout.theme === 'dark' ? 'light' : 'dark'"
        >
          <v-icon :name="state.layout.theme === 'dark' ? 'bi-sun' : 'bi-moon'" scale="0.9" />
        </button>
        <button
          class="btn btn-ghost btn-icon"
          :class="{ 'bg-hover': state.layout.showPublisher }"
          :title="state.layout.showPublisher ? 'Hide Publisher' : 'Show Publisher'"
          :aria-pressed="state.layout.showPublisher"
          @click="togglePane('showPublisher')"
        >
          <v-icon name="px-layout-sidebar-left" scale="0.9" />
        </button>
        <button
          class="btn btn-ghost btn-icon"
          :class="{ 'bg-hover': state.layout.showMonitor }"
          :title="state.layout.showMonitor ? 'Hide Monitor' : 'Show Monitor'"
          :aria-pressed="state.layout.showMonitor"
          @click="togglePane('showMonitor')"
        >
          <v-icon name="px-layout-sidebar-right" scale="0.9" />
        </button>
      </div>
    </div>

    <!-- Topic bar -->
    <div class="@container flex items-center gap-2.5">
      <!-- On the automatic page: one tab per section that is listening, like browser tabs. Closing a tab stops listening and publishing. -->
      <div v-if="automatic" class="flex min-w-0 flex-1 gap-1 overflow-x-auto">
        <div
          v-for="tab in tabs"
          :key="tab.id"
          class="selectable flex h-[34px] max-w-56 min-w-28 items-center border border-border pl-3"
          :class="tab.id === section.id ? 'selectable-active text-text' : 'text-muted'"
          :title="tab.topic"
          @click="openSection(tab)"
          @contextmenu.prevent="menu = { x: $event.clientX, y: $event.clientY, tab }"
        >
          <span class="flex-1 truncate">{{ tab.name }}</span>
          <button class="btn btn-ghost size-7 shrink-0 p-0 text-muted hover:text-text" title="Close tab (stop listening and publishing)" aria-label="Close tab" @click.stop="closeTab(tab)">
            <v-icon name="io-close" scale="0.8" />
          </button>
        </div>
      </div>
      <TopicSelect v-else :model-value="section.topic" @update:model-value="selectTopic(section, $event)" />
      <template v-if="menu">
        <div class="fixed inset-0 z-10" @click="menu = null" @contextmenu.prevent="menu = null" />
        <ul
          class="fixed z-20 min-w-28 rounded-window border border-border bg-surface p-1.5 whitespace-nowrap"
          :style="{ left: menu.x + 'px', top: menu.y + 'px' }"
        >
          <li class="selectable px-2.5 py-1.5" @click="reloadTab(menu.tab), (menu = null)">Reload tab</li>
          <li class="selectable px-2.5 py-1.5" @click="closeTabs(menu.tab)">Close other tabs</li>
          <li class="selectable px-2.5 py-1.5" @click="closeTabs()">Close all tabs</li>
        </ul>
      </template>

      <!-- Another application uses this topic with a different type structure: it will not match with this section -->
      <StatusPill
        v-if="(topic?.type_variants ?? 1) > 1"
        color="danger"
        :title="`Applications use this topic with ${topic?.type_variants} different type structures. Only one of them is used here; the others do not receive or send samples to this section.`"
      >
        {{ topic?.type_variants }} type variants
      </StatusPill>

      <div v-if="qos" class="group relative">
        <!-- Narrow width: a single "QoS" chip, like the compact mode in the GUI -->
        <StatusPill color="muted" class="@3xl:hidden">QoS</StatusPill>
        <div class="hidden gap-1.5 @3xl:flex">
          <StatusPill :color="qos.reliability === 'Reliable' ? 'success' : 'muted'">{{ qos.reliability }}</StatusPill>
          <StatusPill :color="qos.durability === 'Volatile' ? 'muted' : 'info'">{{ qos.durability }}</StatusPill>
          <StatusPill color="muted">{{ qos.liveliness }}</StatusPill>
        </div>

        <!-- QoS detail tooltip: appears only after the cursor has rested here for 0.5 s, hides at once -->
        <div
          class="invisible absolute top-full right-0 z-20 mt-2 rounded-window border border-border bg-surface p-3 whitespace-nowrap opacity-0 transition-[opacity,visibility] group-hover:visible group-hover:opacity-100 group-hover:delay-500"
        >
          <p class="mb-1.5 text-muted">QoS ({{ automatic ? 'discovered' : 'topics.yaml' }})</p>
          <dl class="grid grid-cols-[auto_auto] gap-x-5 gap-y-1.5">
            <dt class="text-muted">Reliability</dt>
            <dd>{{ qos.reliability }}</dd>
            <dt class="text-muted">Max blocking</dt>
            <dd>{{ qos.max_blocking }}</dd>
            <dt class="text-muted">Durability</dt>
            <dd>{{ qos.durability }}</dd>
            <dt class="text-muted">Liveliness</dt>
            <dd>{{ qos.liveliness }}</dd>
            <dt class="text-muted">Lease duration</dt>
            <dd>{{ qos.lease_duration }}</dd>
          </dl>
        </div>
      </div>
    </div>

    <!-- Left panel (JSON) | splitter | right panel (Monitor) -->
    <div ref="panes" class="flex min-h-0 flex-1">
      <!-- The Publisher only gets a fixed width while the Monitor is visible; alone it fills the row -->
      <div
        v-if="state.layout.showPublisher"
        :class="state.layout.showMonitor ? 'shrink-0' : 'min-w-0 flex-1'"
        :style="state.layout.showMonitor ? { width: state.layout.requestRatio * 100 + '%', minWidth: MIN_PANE + 'px' } : {}"
      >
        <PublisherPane :section="section" />
      </div>
      <VSplitter v-if="state.layout.showPublisher && state.layout.showMonitor" quiet @drag="resizePanes" />
      <div v-if="state.layout.showMonitor" class="min-w-0 flex-1">
        <MonitorPane :section="section" />
      </div>
      <p v-if="!state.layout.showPublisher && !state.layout.showMonitor" class="m-auto text-muted">
        Publisher and Monitor are hidden.
      </p>
    </div>
  </div>
</template>
