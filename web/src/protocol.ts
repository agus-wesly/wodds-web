export interface TopicInfo {
  name: string
  idl: string
  default_json: string
  type_variants?: number // automatic page only: more than 1 = applications use this topic with different type structures
  qos: {
    reliability: string
    durability: string
    liveliness: string
    max_blocking: string
    lease_duration: string
  }
}

// NOTE(wesly): This values must match in src/server.cpp

export enum BrowserToServerMessageType {
  Publish = 0,
  StartPublish = 1,
  StopPublish = 2,
  Listen = 3,
  Unlisten = 4,
  Refresh = 9, // automatic page only: restart discovery from scratch
}

// Server -> browser
export enum ServerToBrowserMessageType {
  Topics = 5,
  Sample = 6,
  PublishState = 7,
  Error = 8,
}

// Server -> browser
export type ServerMessage =
  | { type: ServerToBrowserMessageType.Topics; session_id: number; topics: TopicInfo[] }
  | { type: ServerToBrowserMessageType.Sample; section_id: number; timestamp: number; samples: string }
  | { type: ServerToBrowserMessageType.PublishState; section_id: number; running: boolean }
  | { type: ServerToBrowserMessageType.Error; section_id: number; message: string } // section_id -1 = not tied to a specific section

// Browser -> server
export type ClientMessage =
  | { type: BrowserToServerMessageType.Publish; section_id: number; topic: string; json: string }
  | { type: BrowserToServerMessageType.StartPublish; section_id: number; topic: string; json: string; hz: number }
  | { type: BrowserToServerMessageType.StopPublish; section_id: number }
  | { type: BrowserToServerMessageType.Listen; section_id: number; topic: string }
  | { type: BrowserToServerMessageType.Unlisten; section_id: number }
  | { type: BrowserToServerMessageType.Refresh; section_id: number } // section_id is not used
