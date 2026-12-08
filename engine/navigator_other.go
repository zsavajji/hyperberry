//go:build !qnx

package main

import (
	"os"

	waLog "github.com/polymorfa/hypermeow/util/log"
)

func connectNavigator(chan<- os.Signal, func(invocation), func(string), waLog.Logger) {}
