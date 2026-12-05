import { createApp } from 'vue'
import { OhVueIcon, addIcons } from 'oh-vue-icons'
import {
  BiArrowClockwise, BiArrowReturnLeft, BiArrowRight, BiBoxArrowLeft, BiBoxArrowRight, BiBraces, BiCheck, BiChevronExpand,
  BiClipboard, BiLock, BiMagic, BiMoon, BiPlusLg, BiSearch, BiSun, BiTable, BiUnlock,
} from 'oh-vue-icons/icons/bi'
import { CoCloudUpload } from 'oh-vue-icons/icons/co'
import { GiBroom, GiSittingDog, GiStarCycle } from 'oh-vue-icons/icons/gi'
import { IoClose } from 'oh-vue-icons/icons/io'
import { PxLayoutSidebarLeft, PxLayoutSidebarRight } from 'oh-vue-icons/icons/px'
import App from './App.vue'
import './style.css'

// Every icon used in the app is registered here, then rendered with <v-icon name="..." />
addIcons(
  BiArrowClockwise, BiArrowReturnLeft, BiArrowRight, BiBoxArrowLeft, BiBoxArrowRight, BiBraces, BiCheck, BiChevronExpand,
  BiClipboard, BiLock, BiMagic, BiMoon, BiPlusLg, BiSearch, BiSun, BiTable, BiUnlock, CoCloudUpload, GiBroom, GiSittingDog, GiStarCycle, IoClose,
  PxLayoutSidebarLeft, PxLayoutSidebarRight,
)

createApp(App).component('v-icon', OhVueIcon).mount('#app')
