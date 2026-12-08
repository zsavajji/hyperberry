//go:build !qnx

package main

func udsOpen(string) (fresh bool, err error) { return false, nil }

func udsClose() {}

func udsAccount(bool) error { return nil }

func udsItem(hubItem, bool) error { return nil }

func udsRemove(string) error { return nil }
