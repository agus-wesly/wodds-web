import { ref } from 'vue'
import { ServerToBrowserMessageType, type ClientMessage, type ServerMessage, type TopicInfo } from './protocol'

// The default page shows the topics the server discovers by itself; /manual shows the ones from topics.yaml
export const automatic = !location.pathname.startsWith('/manual')

// One WebSocket connection per tab = one session on the server.
const connected = ref(false)
const sessionId = ref<number | null>(null)
const topics = ref<TopicInfo[]>([])

type Handler = (message: ServerMessage) => void
const handlers = new Set<Handler>()
let socket: WebSocket | null = null

function connect() {
  const protocol = location.protocol === 'https:' ? 'wss' : 'ws'
  socket = new WebSocket(`${protocol}://${location.host}${automatic ? '/ws/auto' : '/ws'}`)

  socket.onmessage = (event) => {
    const message = JSON.parse(event.data) as ServerMessage
    if (message.type === ServerToBrowserMessageType.Topics) {
      connected.value = true
      sessionId.value = message.session_id
      topics.value = message.topics
    }
    handlers.forEach((handler) => handler(message))
  }

  // Connection lost = the session on the server has been destroyed. Reconnect as a new session.
  socket.onclose = () => {
    connected.value = false
    sessionId.value = null
    setTimeout(connect, 1000)
  }
}

function send(message: ClientMessage) {
  if (socket?.readyState === WebSocket.OPEN) socket.send(JSON.stringify(message))
}

// Registers a handler for server messages; returns a function that unregisters it.
function onMessage(handler: Handler) {
  handlers.add(handler)
  return () => handlers.delete(handler)
}

export function useWodds() {
  if (!socket) connect()
  return { connected, sessionId, topics, send, onMessage }
}
