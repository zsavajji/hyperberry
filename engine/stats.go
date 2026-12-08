package main

import (
	"bytes"
	"encoding/json"
	"fmt"
	"os"
	"runtime"
	"time"

	waLog "github.com/polymorfa/hypermeow/util/log"
)

const statsEvery = time.Hour

const batteryStatus = "/pps/system/BattMgr/status"

func logStats(log waLog.Logger) {
	for {
		log.Infof("%s", statsLine(os.ReadFile(batteryStatus)))
		time.Sleep(statsEvery)
	}
}

func statsLine(pps []byte, err error) string {
	battery := "?"
	if err == nil {
		if level, ok := batteryLevel(pps); ok {
			battery = fmt.Sprintf("%d%%", level)
		}
	}
	return fmt.Sprintf("stats: %s, %d goroutines, battery %s", memUsage(), runtime.NumGoroutine(), battery)
}

// The PPS object holds a line `BatteryInfo:json:{"BatteryStatus":[{"StateOfCharge":87,...}],...}`.
func batteryLevel(pps []byte) (level int, ok bool) {
	_, js, found := bytes.Cut(pps, []byte("BatteryInfo:json:"))
	if !found {
		return 0, false
	}
	if i := bytes.IndexByte(js, '\n'); i >= 0 {
		js = js[:i]
	}
	var info struct {
		BatteryStatus []struct{ StateOfCharge int }
	}
	if json.Unmarshal(js, &info) != nil || len(info.BatteryStatus) == 0 {
		return 0, false
	}
	return info.BatteryStatus[0].StateOfCharge, true
}
