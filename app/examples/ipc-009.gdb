# SPDX-License-Identifier: Apache-2.0
# IPC-009, ARMv7-M DEBUG at ec3f882d0446bbd224d05b920f657f8e96a05bda.
# Run from the repository root with the extended rendezvous ELF loaded.
set pagination off
set confirm off
target remote | qemu-system-arm -machine lm3s6965evb -display none -monitor none -serial file:build/armv7m_extended_rendezvous_priority/ipc-009.uart -kernel build/armv7m_extended_rendezvous_priority/rk0_extended_rendezvous_priority.elf -S -gdb stdio

# H retries while A is still waiting for S. Save the buffer addresses
# before kChannelClearReply_ clears the channel's destination pointers.
tbreak 10_extended_rendezvous_priority.c:249
continue
set $aReply = (ULONG *)channel.data.invocation.replyPtr
set $aBytes = channel.data.invocation.replyBytesPtr
set $hReply = &reply
set $hBytes = &replyBytes

define snapshot
  set $ch = $arg0
  if $ch == &channel
    set $caller = aHandle
    set $value = $aReply
    set $size = $aBytes
  else
    set $caller = hHandle
    set $value = $hReply
    set $size = $hBytes
  end
  set $server = $ch->receiver
  printf "IPC %s id=%lu state=%d sender=%d wait=%d caller=%x/%u server=%x/%u reply=0x%08lx/%lu\n", $arg1, $ch->data.invocation.callId, $ch->state, $ch->sender == $caller, $caller->waitingChannelPtr == $ch, $caller->status, $caller->priority, $server->status, $server->priority, *$value, *$size
end

snapshot &channel "app:249"
break kchannel.c:566
commands
  silent
  snapshot kobj "core:566"
  continue
end

break 10_extended_rendezvous_priority.c:467
commands
  silent
  snapshot &channel "app:467"
  continue
end

break kchannel.c:803
commands
  silent
  snapshot kobj "core:803"
  continue
end

break kchannel.c:578
commands
  silent
  snapshot kobj "core:578"
  continue
end

break kchannel.c:579
commands
  silent
  snapshot kobj "core:579"
  printf "IPC result=%d\n", err
  continue
end

break kchannel.c:586
commands
  silent
  snapshot kobj "core:586"
  continue
end

break kchannel.c:587
commands
  silent
  snapshot kobj "core:587"
  printf "IPC wake=%d\n", wakeErr
  continue
end

break kchannel.c:590
commands
  silent
  snapshot kobj "core:590"
  printf "IPC result=%d\n", err
  continue
end

break kchannel.c:805
commands
  silent
  snapshot kobj "core:805"
  printf "IPC result=%d\n", err
  continue
end

break 10_extended_rendezvous_priority.c:304
commands
  silent
  snapshot &channel "app:304"
  continue
end

break 10_extended_rendezvous_priority.c:469
commands
  silent
  snapshot &channel "app:469"
  continue
end

break 10_extended_rendezvous_priority.c:317
commands
  silent
  snapshot &aChannel "app:317"
  continue
end

break 10_extended_rendezvous_priority.c:251
commands
  silent
  snapshot &aChannel "app:251"
  continue
end

set $aReturned = 0
break 10_extended_rendezvous_priority.c:319
set $returnBreakpoint = $bpnum
commands
  silent
  snapshot &aChannel "app:319"
  set $aReturned = 1
  continue
end

# S can print PASS before the lower-priority A resumes from its reply.
tbreak 10_extended_rendezvous_priority.c:480
continue
if !$aReturned
  # Replace the automatic continuation at A's return with a final stop.
  commands $returnBreakpoint
    silent
    snapshot &aChannel "app:319"
  end
  continue
end
kill
quit
