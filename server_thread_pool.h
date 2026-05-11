#ifndef P2_SERVER_THREAD_POOL_H
#define P2_SERVER_THREAD_POOL_H

/* Mutex locking order:
 * sys->canvases
 * sys->sprites
 * sys->canvas_id
 * sys->sprite_id
 * sys->placement_id
 * sys->users->data->sessions
 */

// TODO

#endif //P2_SERVER_THREAD_POOL_H
