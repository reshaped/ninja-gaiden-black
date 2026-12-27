#import <Foundation/Foundation.h>

#include "mac/player_profile.h"
#include <filesystem>
#include <stdexcept>

std::string ngb::mac::player_profile()
{
    @autoreleasepool {
        auto files = NSFileManager.defaultManager;
        NSError *error = nil;
        NSURL *support = [files URLForDirectory:NSApplicationSupportDirectory
                                       inDomain:NSUserDomainMask
                              appropriateForURL:nil
                                         create:YES
                                          error:&error];
        NSURL *folder = [support URLByAppendingPathComponent:@"NGB"
                                                 isDirectory:YES];
        if (!folder || ![files createDirectoryAtURL:folder
                           withIntermediateDirectories:YES
                                            attributes:nil
                                                 error:&error]) {
            throw std::runtime_error(std::string("no folder for the saves: ") +
                                     error.localizedDescription.UTF8String);
        }
        // The home folder can be a link. Name the place where the saves are.
        return std::filesystem::canonical(folder.fileSystemRepresentation) /
               "profile.sqlite";
    }
}
