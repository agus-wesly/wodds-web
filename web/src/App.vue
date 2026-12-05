<script setup lang="ts">
import { onBeforeUnmount, onMounted } from 'vue'
import MainPanel from './components/MainPanel.vue'
import ModeSwitch from './components/ModeSwitch.vue'
import SearchPopup from './components/SearchPopup.vue'
import Sidebar from './components/Sidebar.vue'
import VSplitter from './components/VSplitter.vue'
import { activeSection, runtime, sendOnce, showToast, state, togglePublish } from './store'
import { automatic, useWodds } from './useWodds'

const { connected } = useWodds()

function resizeSidebar(dx: number) {
  state.layout.sidebarWidth = Math.min(Math.max(state.layout.sidebarWidth + dx, 160), 500)
}

// Same shortcuts as the GUI. Handled in the capture phase so the editor does not swallow them.
function onKeydown(event: KeyboardEvent) {
  if (!event.ctrlKey) return
  const section = activeSection.value
  const key = event.key.toLowerCase()

  if (key === 'enter' && section) event.shiftKey ? togglePublish(section) : sendOnce(section)
  else if (key === 's') showToast('Layout saved !') // state is always saved automatically to localStorage
  else if (key === 'p') runtime.searchOpen = true
  else if (key === 'b') state.layout.showSidebar = !state.layout.showSidebar
  else return

  event.preventDefault()
  event.stopPropagation()
}

onMounted(() => window.addEventListener('keydown', onKeydown, true))
onBeforeUnmount(() => window.removeEventListener('keydown', onKeydown, true))
</script>

<template>
  <div class="flex h-full">
    <template v-if="state.layout.showSidebar">
      <aside class="flex shrink-0 flex-col bg-surface p-3" :style="{ width: state.layout.sidebarWidth + 'px' }">
        <div class="min-h-0 flex-1 overflow-y-auto">
          <Sidebar />
        </div>
      </aside>
      <VSplitter @drag="resizeSidebar" />
    </template>

    <main class="min-w-0 flex-1 p-3">
      <MainPanel v-if="activeSection" :section="activeSection" />
      <div v-else class="flex h-full flex-col">
        <div class="flex h-8 items-center justify-between">
          <button
            class="btn btn-ghost btn-icon text-muted hover:text-text"
            :title="state.layout.showSidebar ? 'Hide sidebar (Ctrl+B)' : 'Show sidebar (Ctrl+B)'"
            :aria-pressed="state.layout.showSidebar"
            @click="state.layout.showSidebar = !state.layout.showSidebar"
          >
            <v-icon :name="state.layout.showSidebar ? 'bi-box-arrow-left' : 'bi-box-arrow-right'" scale="0.9" />
          </button>
          <ModeSwitch class="mr-2 ml-auto" />
          <button
            class="btn btn-ghost btn-icon"
            :title="state.layout.theme === 'dark' ? 'Switch to light mode' : 'Switch to dark mode'"
            :aria-label="state.layout.theme === 'dark' ? 'Switch to light mode' : 'Switch to dark mode'"
            @click="state.layout.theme = state.layout.theme === 'dark' ? 'light' : 'dark'"
          >
            <v-icon :name="state.layout.theme === 'dark' ? 'bi-sun' : 'bi-moon'" scale="0.9" />
          </button>
        </div>
        <p class="m-auto text-muted">{{ automatic ? 'Select a topic in the sidebar to listen to it.' : 'Create a section with + in the sidebar to start publishing.' }}</p>
      </div>
    </main>
  </div>

  <!-- Shown outside the sidebar so it stays visible while the sidebar is hidden -->
  <p v-if="!connected" class="fixed bottom-3 left-3 z-20 rounded-frame border border-border bg-surface px-2.5 py-1.5 text-danger-hover">
    Disconnected, reconnecting...
  </p>

  <SearchPopup v-if="runtime.searchOpen" @close="runtime.searchOpen = false" />

  <div
    v-if="runtime.toast.visible"
    class="fixed top-5 right-5 z-40 rounded-lg border border-accent bg-surface px-4 py-3"
  >
    {{ runtime.toast.message }}
  </div>
</template>
